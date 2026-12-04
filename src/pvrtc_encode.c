/* PVRTC / PVRTC2 encoder.
 *
 * The encoder models the decoder exactly: two low resolution colour images
 * (A and B) plus a full resolution modulation signal.  It
 *   1. initialises A with a tent-filtered downsample (the bilinear basis of
 *      the decoder, which is the least-squares low pass for that basis),
 *   2. initialises B from the per-block residual extremes,
 *   3. alternates exact per-texel modulation selection with closed-form
 *      least-squares updates of B (per word) and A (per word, over the
 *      word's full 7x7 / 15x7 support),
 *   4. quantises the endpoints to the bit depths of the format and re-selects
 *      the modulation against the quantised values before packing.
 *
 * SPDX-License-Identifier: MIT */
#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pvrtc_internal.h"


typedef struct fvec {
    float v[4];
} fvec;

typedef struct enc_ctx {
    const uint8_t *src;
    int w, h;
    int bw, bh, bpp, gen2;
    int ww, wh;
    int translucent;
    unsigned char *opaque; /* per word: 1 = use the 5:5:4 layout */
    fvec *a, *b;
    unsigned char *mod; /* quantised modulation code per texel */
    const float *pw;    /* per texel perceptual weight (1 when disabled) */
} enc_ctx;

static float weight_of_code(int code, int bpp);
static void select_modulation(enc_ctx *c);

static void sample_src(const enc_ctx *c, int x, int y, float out[4])
{
    int xx = x, yy = y;
    if (xx < 0) xx = 0;
    if (yy < 0) yy = 0;
    if (xx >= c->w) xx = c->w - 1;
    if (yy >= c->h) yy = c->h - 1;
    const uint8_t *p = c->src + ((size_t)yy * (size_t)c->w + (size_t)xx) * 4;
    out[0] = (float)p[0];
    out[1] = (float)p[1];
    out[2] = (float)p[2];
    out[3] = (float)p[3];
}

/* Per texel weight for the error metric.
 *
 * The stored payload is linear light, but it is displayed through the sRGB
 * transfer, so an error of one unit in the darks is worth much more to a
 * viewer than one unit near white.  Weighting each squared error by
 * (d sRGB / d linear)^2 at the source luma makes the encoder spend its bits
 * where they are visible.  Clamped: without a ceiling a single near-black
 * texel would dominate its whole word. */
static float px_weight(const enc_ctx *c, int x, int y)
{
    if (!c->pw)
        return 1.0f;
    return c->pw[(size_t)y * (size_t)c->w + (size_t)x];
}

static float srgb_slope_weight(const uint8_t *p)
{
    double l = (0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2]) / 255.0;
    double d = l <= 0.0031308 ? 12.92 : (1.055 / 2.4) * pow(l, 1.0 / 2.4 - 1.0);
    float w = (float)(d * d);
    if (w < 1.0f)
        w = 1.0f;
    if (w > 16.0f)
        w = 16.0f;
    return w;
}

/* Raster index of a word, mirroring the decoder's wrap (PVRTC1) or clamp
 * (PVRTC2) behaviour.  The endpoint arrays are stored raster-ordered; only
 * the packed output uses Morton order for PVRTC1. */
static int widx(const enc_ctx *c, int X, int Y)
{
    if (c->gen2) {
        if (X < 0) X = 0;
        if (Y < 0) Y = 0;
        if (X >= c->ww) X = c->ww - 1;
        if (Y >= c->wh) Y = c->wh - 1;
        return Y * c->ww + X;
    }
    X %= c->ww;
    Y %= c->wh;
    if (X < 0) X += c->ww;
    if (Y < 0) Y += c->wh;
    return Y * c->ww + X;
}

/* Bilinear weights of the four words influencing texel (x,y). */
static void bilinear_weights(const enc_ctx *c, int x, int y, int idx[4],
                             float wts[4])
{
    int XL = pvrtc_floor_div(x - c->bw / 2, c->bw);
    int YL = pvrtc_floor_div(y - c->bh / 2, c->bh);
    int xr = (x - c->bw / 2) - c->bw * XL;
    int yr = (y - c->bh / 2) - c->bh * YL;
    float inv = 1.0f / (float)(c->bw * c->bh);
    int dx, dy, k = 0;
    for (dy = 0; dy < 2; ++dy) {
        for (dx = 0; dx < 2; ++dx) {
            int wx = dx == 0 ? (c->bw - xr) : xr;
            int wy = dy == 0 ? (c->bh - yr) : yr;
            wts[k] = (float)(wx * wy) * inv;
            idx[k] = widx(c, XL + dx, YL + dy);
            ++k;
        }
    }
}

static void interp_a(const enc_ctx *c, int x, int y, float out[4])
{
    int idx[4];
    float wts[4];
    int k;
    bilinear_weights(c, x, y, idx, wts);
    out[0] = out[1] = out[2] = out[3] = 0.0f;
    for (k = 0; k < 4; ++k) {
        const fvec *a = &c->a[idx[k]];
        out[0] += wts[k] * a->v[0];
        out[1] += wts[k] * a->v[1];
        out[2] += wts[k] * a->v[2];
        out[3] += wts[k] * a->v[3];
    }
}

/* Initial A.
 *
 * Default: normalised convolution with the decoder's bilinear tent, which is
 * the least-squares low pass for that basis. */
static void init_a(enc_ctx *c)
{
    int X, Y, dx, dy, i;
    for (Y = 0; Y < c->wh; ++Y) {
        for (X = 0; X < c->ww; ++X) {
            int sx = X * c->bw + c->bw / 2;
            int sy = Y * c->bh + c->bh / 2;
            float acc[4] = {0, 0, 0, 0};
            float wsum = 0.0f;
            fvec *a = &c->a[Y * c->ww + X];
            for (dy = -(c->bh - 1); dy <= c->bh - 1; ++dy) {
                for (dx = -(c->bw - 1); dx <= c->bw - 1; ++dx) {
                    float w = (float)((c->bw - abs(dx)) * (c->bh - abs(dy)));
                    float s[4];
                    if (w <= 0.0f)
                        continue;
                    sample_src(c, sx + dx, sy + dy, s);
                    for (i = 0; i < 4; ++i)
                        acc[i] += w * s[i];
                    wsum += w;
                }
            }
            for (i = 0; i < 4; ++i)
                a->v[i] = acc[i] / wsum;
        }
    }
}

/* Squared error of one block for a candidate colour B, using the best
 * modulation code for every texel.  Does not modify the context. */
static float block_error(const enc_ctx *c, int X, int Y, const float cand[4])
{
    int dx, dy, i, k, levels = c->bpp == 2 ? 2 : 4;
    float total = 0.0f;
    for (dy = 0; dy < c->bh; ++dy) {
        for (dx = 0; dx < c->bw; ++dx) {
            int x = X * c->bw + dx, y = Y * c->bh + dy;
            float A[4], s[4], best = 1e30f;
            if (x >= c->w || y >= c->h)
                continue;
            interp_a(c, x, y, A);
            sample_src(c, x, y, s);
            for (k = 0; k < levels; ++k) {
                float w = weight_of_code(k, c->bpp), err = 0.0f, ea;
                for (i = 0; i < 3; ++i) {
                    float d = A[i] * (1.0f - w) + cand[i] * w - s[i];
                    err += d * d;
                }
                ea = A[3] * (1.0f - w) + cand[3] * w - s[3];
                err = px_weight(c, x, y) * err + ea * ea;
                if (err < best)
                    best = err;
            }
            total += best;
        }
    }
    return total;
}

/* Initial B: pick, per word, the endpoint that lets the four modulation
 * levels bracket the residual of the smooth image A.  Candidates along the
 * residual span (both directions) are scored exactly. */
static void init_b(enc_ctx *c)
{
    static const float scales[] = {0.15f, 0.25f, 0.4f, 0.55f, 0.7f, 0.85f, 1.0f,
                                   1.2f, 1.4f, 1.7f, 2.0f, 2.4f, 2.8f, 3.2f};
    int X, Y, dx, dy, i, sc, sg;

    for (Y = 0; Y < c->wh; ++Y) {
        for (X = 0; X < c->ww; ++X) {
            float centre[4], rmin[4], rmax[4], cand[4], best[4];
            float best_err = 1e30f;
            fvec *b = &c->b[Y * c->ww + X];
            int sx = X * c->bw + c->bw / 2;
            int sy = Y * c->bh + c->bh / 2;

            interp_a(c, sx, sy, centre);
            for (i = 0; i < 4; ++i) {
                rmin[i] = 1e30f;
                rmax[i] = -1e30f;
            }
            for (dy = 0; dy < c->bh; ++dy) {
                for (dx = 0; dx < c->bw; ++dx) {
                    int x = X * c->bw + dx, y = Y * c->bh + dy;
                    float A[4], s[4];
                    if (x >= c->w || y >= c->h)
                        continue;
                    interp_a(c, x, y, A);
                    sample_src(c, x, y, s);
                    for (i = 0; i < 4; ++i) {
                        float d = s[i] - A[i];
                        if (d < rmin[i]) rmin[i] = d;
                        if (d > rmax[i]) rmax[i] = d;
                    }
                }
            }
            for (i = 0; i < 4; ++i) {
                best[i] = centre[i];
                cand[i] = centre[i];
            }
            best_err = block_error(c, X, Y, best);
            for (sg = 0; sg < 2; ++sg) {
                for (sc = 0; sc < (int)(sizeof(scales) / sizeof(scales[0])); ++sc) {
                    for (i = 0; i < 4; ++i) {
                        float span = rmax[i] - rmin[i];
                        float amp = span * scales[sc];
                        /* Positive direction reaches up from the mean; the
                         * negative direction mirrors it for blocks whose
                         * residual is dominated by darker texels. */
                        cand[i] = sg == 0 ? centre[i] + amp : centre[i] - amp;
                        if (cand[i] < 0.0f) cand[i] = 0.0f;
                        if (cand[i] > 255.0f) cand[i] = 255.0f;
                    }
                    {
                        float err = block_error(c, X, Y, cand);
                        if (err < best_err) {
                            best_err = err;
                            for (i = 0; i < 4; ++i)
                                best[i] = cand[i];
                        }
                    }
                }
            }
            for (i = 0; i < 4; ++i)
                b->v[i] = best[i];
        }
    }
}

static float weight_of_code(int code, int bpp)
{
    if (bpp == 2)
        return code ? 1.0f : 0.0f;
    return (float)pvrtc_rep_vals[code] / 8.0f;
}

/* Pick the best modulation code for every texel with the current endpoints. */
static void select_modulation(enc_ctx *c)
{
    int x, y;
    for (y = 0; y < c->h; ++y) {
        for (x = 0; x < c->w; ++x) {
            float A[4], s[4];
            int XM = x / c->bw, YM = y / c->bh;
            const fvec *b = &c->b[YM * c->ww + XM];
            int levels = c->bpp == 2 ? 2 : 4;
            int best = 0, i, k;
            float best_err = 1e30f;

            interp_a(c, x, y, A);
            sample_src(c, x, y, s);
            for (k = 0; k < levels; ++k) {
                float w = weight_of_code(k, c->bpp);
                float err = 0.0f, ea;
                for (i = 0; i < 3; ++i) {
                    float v = A[i] * (1.0f - w) + b->v[i] * w;
                    float d = v - s[i];
                    err += d * d;
                }
                ea = A[3] * (1.0f - w) + b->v[3] * w - s[3];
                err = px_weight(c, x, y) * err + ea * ea;
                if (err < best_err) {
                    best_err = err;
                    best = k;
                }
            }
            c->mod[(size_t)y * (size_t)c->w + (size_t)x] = (unsigned char)best;
        }
    }
}

/* Closed-form least squares update of B for one word. */
static void refine_b(enc_ctx *c, int X, int Y)
{
    float num[4] = {0, 0, 0, 0};
    float den[4] = {0, 0, 0, 0};
    int dx, dy, i;
    fvec *b = &c->b[Y * c->ww + X];
    for (dy = 0; dy < c->bh; ++dy) {
        for (dx = 0; dx < c->bw; ++dx) {
            int x = X * c->bw + dx, y = Y * c->bh + dy;
            float A[4], s[4], w, p;
            if (x >= c->w || y >= c->h)
                continue;
            interp_a(c, x, y, A);
            sample_src(c, x, y, s);
            w = weight_of_code(c->mod[(size_t)y * (size_t)c->w + (size_t)x], c->bpp);
            if (w <= 0.0f)
                continue;
            p = px_weight(c, x, y);
            for (i = 0; i < 4; ++i) {
                float cw_i = i == 3 ? 1.0f : p;
                num[i] += cw_i * w * (s[i] - A[i] * (1.0f - w));
                den[i] += cw_i * w * w;
            }
        }
    }
    for (i = 0; i < 4; ++i) {
        if (den[i] > 1e-4f) {
            float v = num[i] / den[i];
            b->v[i] = v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v);
        }
    }
}

/* Closed-form least squares update of A for one word, over its support. */
static void refine_a(enc_ctx *c, int X, int Y)
{
    float num[4] = {0, 0, 0, 0};
    float den[4] = {0, 0, 0, 0};
    int cx = X * c->bw + c->bw / 2;
    int cy = Y * c->bh + c->bh / 2;
    int i, dx, dy;
    fvec *a = &c->a[Y * c->ww + X];
    for (dy = -(c->bh - 1); dy <= c->bh - 1; ++dy) {
        for (dx = -(c->bw - 1); dx <= c->bw - 1; ++dx) {
            int x = cx + dx, y = cy + dy;
            int idx[4], k, hit = -1;
            float wts[4], A[4], s[4], t, w;
            if (x < 0 || y < 0 || x >= c->w || y >= c->h)
                continue;
            bilinear_weights(c, x, y, idx, wts);
            for (k = 0; k < 4; ++k)
                if (idx[k] == Y * c->ww + X)
                    hit = k;
            if (hit < 0)
                continue;
            t = wts[hit];
            interp_a(c, x, y, A);
            sample_src(c, x, y, s);
            w = weight_of_code(c->mod[(size_t)y * (size_t)c->w + (size_t)x], c->bpp);
            {
                float k2 = t * (1.0f - w);
                float p = px_weight(c, x, y);
                for (i = 0; i < 4; ++i) {
                    float base = A[i] - t * a->v[i];
                    float bv = c->b[((y / c->bh) * c->ww) + (x / c->bw)].v[i];
                    float target = s[i] - base * (1.0f - w) - bv * w;
                    float cw_i = i == 3 ? 1.0f : p;
                    num[i] += cw_i * k2 * target;
                    den[i] += cw_i * k2 * k2;
                }
            }
        }
    }
    for (i = 0; i < 4; ++i) {
        if (den[i] > 1e-4f) {
            float v = num[i] / den[i];
            a->v[i] = v < 0.0f ? 0.0f : (v > 255.0f ? 255.0f : v);
        }
    }
}

/* Nearest representable value for a channel with `bits` stored bits, returned
 * at 8-bit scale using the decoder's bit replication. */
static float quantise(float v, int bits)
{
    unsigned levels = (1u << bits) - 1u;
    float t = v * (float)levels / 255.0f;
    int q = (int)(t + 0.5f);
    unsigned expanded;
    if (q < 0) q = 0;
    if ((unsigned)q > levels) q = levels;
    switch (bits) {
    case 5: return (float)((q << 3) | (q >> 2));
    case 4: expanded = pvrtc_e4to5((unsigned)q); break;
    case 3: expanded = pvrtc_e3to5((unsigned)q); break;
    default: return (float)(q << 3);
    }
    return (float)((expanded << 3) | (expanded >> 2));
}

/* Quantise the 4-bit alpha stored value for the given padding. */
static int quantise_alpha(float v, int pad_one)
{
    int q = (int)(v * 7.0f / 255.0f + 0.5f);
    if (q < 0) q = 0;
    if (q > 7) q = 7;
    return pad_one ? ((q << 1) | 1) : (q << 1);
}

/* Snap every endpoint to the bit depth the format actually stores. */
static void quantise_endpoints(enc_ctx *c)
{
    int i;
    for (i = 0; i < c->ww * c->wh; ++i) {
        if (!c->opaque[i]) {
            c->a[i].v[0] = quantise(c->a[i].v[0], 4);
            c->a[i].v[1] = quantise(c->a[i].v[1], 4);
            c->a[i].v[2] = quantise(c->a[i].v[2], 3);
            c->a[i].v[3] = (float)quantise_alpha(c->a[i].v[3], 0) * 17.0f;
            c->b[i].v[0] = quantise(c->b[i].v[0], 4);
            c->b[i].v[1] = quantise(c->b[i].v[1], 4);
            c->b[i].v[2] = quantise(c->b[i].v[2], 4);
            c->b[i].v[3] = (float)quantise_alpha(c->b[i].v[3], c->gen2) * 17.0f;
        } else {
            c->a[i].v[0] = quantise(c->a[i].v[0], 5);
            c->a[i].v[1] = quantise(c->a[i].v[1], 5);
            c->a[i].v[2] = quantise(c->a[i].v[2], 4);
            c->a[i].v[3] = 255.0f;
            c->b[i].v[0] = quantise(c->b[i].v[0], 5);
            c->b[i].v[1] = quantise(c->b[i].v[1], 5);
            c->b[i].v[2] = quantise(c->b[i].v[2], 5);
            c->b[i].v[3] = 255.0f;
        }
    }
}

/* One quantisation step of a channel, in 8-bit units. */
static int channel_step(int ch, int opaque)
{
    if (ch == 3)
        return opaque ? 0 : 16;
    if (opaque)
        return ch == 2 ? 16 : 8;   /* 5:5:4 */
    return ch == 2 ? 32 : 16;      /* 4:4:3 */
}

/* Best achievable error for one texel with the current endpoints. */
static float pixel_best_error(const enc_ctx *c, int x, int y)
{
    const fvec *b = &c->b[((y / c->bh) * c->ww) + (x / c->bw)];
    int levels = c->bpp == 2 ? 2 : 4;
    float A[4], s[4], best = 1e30f;
    int k, i;

    interp_a(c, x, y, A);
    sample_src(c, x, y, s);
    for (k = 0; k < levels; ++k) {
        float w = weight_of_code(k, c->bpp), err = 0.0f, ea;
        for (i = 0; i < 3; ++i) {
            float d = A[i] * (1.0f - w) + b->v[i] * w - s[i];
            err += d * d;
        }
        ea = A[3] * (1.0f - w) + b->v[3] * w - s[3];
        err = px_weight(c, x, y) * err + ea * ea;
        if (err < best)
            best = err;
    }
    return best;
}

/* Total error of every texel whose reconstruction uses word (X,Y). */
static float support_error(const enc_ctx *c, int X, int Y)
{
    int cx = X * c->bw + c->bw / 2;
    int cy = Y * c->bh + c->bh / 2;
    int dx, dy;
    float total = 0.0f;
    for (dy = -(c->bh - 1); dy <= c->bh - 1; ++dy) {
        for (dx = -(c->bw - 1); dx <= c->bw - 1; ++dx) {
            int x = cx + dx, y = cy + dy;
            if (x < 0 || y < 0 || x >= c->w || y >= c->h)
                continue;
            total += pixel_best_error(c, x, y);
        }
    }
    return total;
}

/* Hill climb the two endpoints of one word, one quantisation step at a time.
 * This optimises the real objective (quantised values, best modulation) rather
 * than its continuous relaxation. */
static void polish_word(enc_ctx *c, int X, int Y, int rounds)
{
    fvec *a = &c->a[Y * c->ww + X];
    fvec *b = &c->b[Y * c->ww + X];
    int opaque = c->opaque[Y * c->ww + X];
    float base = support_error(c, X, Y);
    int round, ch, dir;

    for (round = 0; round < rounds; ++round) {
        int improved = 0;
        for (ch = 0; ch < 4; ++ch) {
            float step = (float)channel_step(ch, opaque);
            if (step <= 0.0f)
                continue;
            for (dir = -1; dir <= 1; dir += 2) {
                float save = a->v[ch], err;
                a->v[ch] = save + (float)dir * step;
                if (a->v[ch] < 0.0f || a->v[ch] > 255.0f) {
                    a->v[ch] = save;
                    continue;
                }
                err = support_error(c, X, Y);
                if (err < base - 1e-4f) {
                    base = err;
                    improved = 1;
                } else {
                    a->v[ch] = save;
                }
            }
        }
        for (ch = 0; ch < 4; ++ch) {
            float step = (float)channel_step(ch, opaque);
            if (step <= 0.0f)
                continue;
            for (dir = -1; dir <= 1; dir += 2) {
                float save = b->v[ch], err;
                b->v[ch] = save + (float)dir * step;
                if (b->v[ch] < 0.0f || b->v[ch] > 255.0f) {
                    b->v[ch] = save;
                    continue;
                }
                err = support_error(c, X, Y);
                if (err < base - 1e-4f) {
                    base = err;
                    improved = 1;
                } else {
                    b->v[ch] = save;
                }
            }
        }
        if (!improved)
            break;
    }
}

/* Fit A and B to the source from their current values, then quantise and
 * polish in the stored domain. */
static void optimise(enc_ctx *c, unsigned flags)
{
    int iter, X, Y, i;

    init_b(c);
    if (!c->translucent) {
        /* Alpha is constant 255 for opaque encodes. */
        for (i = 0; i < c->ww * c->wh; ++i) {
            c->a[i].v[3] = 255.0f;
            c->b[i].v[3] = 255.0f;
        }
    }

    {
        int passes = (flags & PVRTC_ENCODE_HIGH_QUALITY) ? 4 : 2;
        for (iter = 0; iter < passes; ++iter) {
            select_modulation(c);
            for (Y = 0; Y < c->wh; ++Y)
                for (X = 0; X < c->ww; ++X)
                    refine_b(c, X, Y);
            select_modulation(c);
            if (flags & PVRTC_ENCODE_HIGH_QUALITY) {
                for (Y = 0; Y < c->wh; ++Y)
                    for (X = 0; X < c->ww; ++X)
                        refine_a(c, X, Y);
            }
        }
        select_modulation(c);
    }

    /* Snap endpoints, then polish in the quantised domain so the stored values
     * (not the float ones) are what the modulation is fitted against. */
    quantise_endpoints(c);
    for (iter = 0; iter < 2; ++iter) {
        select_modulation(c);
        for (Y = 0; Y < c->wh; ++Y)
            for (X = 0; X < c->ww; ++X)
                refine_b(c, X, Y);
        quantise_endpoints(c);
    }
    /* Coordinate descent on the quantised endpoints (skipped by --fast). */
    if (flags & PVRTC_ENCODE_HIGH_QUALITY) {
        int sweep;
        for (sweep = 0; sweep < 3; ++sweep)
            for (Y = 0; Y < c->wh; ++Y)
                for (X = 0; X < c->ww; ++X)
                    polish_word(c, X, Y, 3);
    }
    select_modulation(c);
}

static int is_pow2(unsigned v)
{
    return v && !(v & (v - 1));
}

int pvrtc_encode(pvrtc_format fmt, const uint8_t *rgba, unsigned width,
                 unsigned height, uint8_t *out, unsigned flags)
{
    enc_ctx c;
    int x, y, i, X, Y, dx, dy;
    int alpha_min = 255;

    if (!rgba || !out)
        return 1;
    if (fmt < PVRTC_FORMAT_1_2BPP_RGB || fmt > PVRTC_FORMAT_2_4BPP)
        return 1;
    if (!pvrtc_dimensions_valid(width, height))
        return 1;

    memset(&c, 0, sizeof(c));
    c.src = rgba;
    c.w = (int)width;
    c.h = (int)height;
    c.bpp = (int)pvrtc_format_bpp(fmt);
    c.gen2 = pvrtc_format_generation(fmt) == 2;
    c.bw = c.bpp == 2 ? 8 : 4;
    c.bh = 4;

    /* PVRTC1 requires power-of-two dimensions and at least 2x2 words. */
    if (!c.gen2 && (!is_pow2(width) || !is_pow2(height)))
        return 1;

    c.ww = (int)((width + (unsigned)c.bw - 1) / (unsigned)c.bw);
    c.wh = (int)((height + 3u) / 4u);
    if (c.ww < 2) c.ww = 2;
    if (c.wh < 2) c.wh = 2;

    for (i = 0; i < (int)(width * height); ++i) {
        if (rgba[(size_t)i * 4 + 3] < alpha_min)
            alpha_min = rgba[(size_t)i * 4 + 3];
    }
    c.translucent = pvrtc_format_has_alpha(fmt) && alpha_min < 255;

    {
        float *pw = (float *)malloc((size_t)c.w * (size_t)c.h * sizeof(*pw));
        if (pw) {
            for (i = 0; i < c.w * c.h; ++i)
                pw[i] = srgb_slope_weight(rgba + (size_t)i * 4);
        }
        c.pw = pw;
    }
    c.a = (fvec *)malloc((size_t)c.ww * (size_t)c.wh * sizeof(*c.a));
    c.b = (fvec *)malloc((size_t)c.ww * (size_t)c.wh * sizeof(*c.b));
    c.opaque = (unsigned char *)malloc((size_t)c.ww * (size_t)c.wh);
    memset(out, 0, pvrtc_encoded_size(fmt, width, height));
    c.mod = (unsigned char *)malloc((size_t)c.w * (size_t)c.h);
    if (!c.a || !c.b || !c.opaque || !c.mod) {
        free(c.a);
        free(c.b);
        free(c.opaque);
        free(c.mod);
        free((void *)c.pw);
        return 2;
    }

    /* Per word alpha mode: words whose texels are all opaque keep the more
     * precise 5:5:4 endpoint layout even in an image that has transparency
     * somewhere else. */
    for (Y = 0; Y < c.wh; ++Y) {
        for (X = 0; X < c.ww; ++X) {
            int op = 1;
            if (c.translucent) {
                for (dy = 0; dy < c.bh && op; ++dy) {
                    for (dx = 0; dx < c.bw && op; ++dx) {
                        int px = X * c.bw + dx, py = Y * c.bh + dy;
                        if (px < c.w && py < c.h &&
                            rgba[((size_t)py * (size_t)c.w + (size_t)px) * 4 + 3] <
                                248)
                            op = 0;
                    }
                }
            }
            c.opaque[Y * c.ww + X] = (unsigned char)op;
        }
    }

    init_a(&c);
    optimise(&c, flags);

    /* Pack words. */
    for (Y = 0; Y < c.wh; ++Y) {
        for (X = 0; X < c.ww; ++X) {
            const fvec *a = &c.a[Y * c.ww + X];
            const fvec *b = &c.b[Y * c.ww + X];
            uint32_t cw = 0;
            uint32_t modbits = 0;
            int opaque = c.opaque[Y * c.ww + X];

            if (opaque) {
                unsigned ar = (unsigned)(a->v[0] * 31.0f / 255.0f + 0.5f);
                unsigned ag = (unsigned)(a->v[1] * 31.0f / 255.0f + 0.5f);
                unsigned ab = (unsigned)(a->v[2] * 15.0f / 255.0f + 0.5f);
                unsigned br = (unsigned)(b->v[0] * 31.0f / 255.0f + 0.5f);
                unsigned bg = (unsigned)(b->v[1] * 31.0f / 255.0f + 0.5f);
                unsigned bb = (unsigned)(b->v[2] * 31.0f / 255.0f + 0.5f);
                if (ar > 31) ar = 31;
                if (ag > 31) ag = 31;
                if (ab > 15) ab = 15;
                if (br > 31) br = 31;
                if (bg > 31) bg = 31;
                if (bb > 31) bb = 31;
                cw |= (br << 26) | (bg << 21) | (bb << 16);
                cw |= 1u << 31;                       /* colour B opaque */
                cw |= (ar << 10) | (ag << 5) | (ab << 1);
                /* Bit 15 is colour A's opacity flag in PVRTC1, but the hard
                 * transition flag (H) in PVRTC2, where bit 31 covers both
                 * endpoints.  Setting it for PVRTC2 would make every opaque
                 * word a hard-transition block. */
                if (!c.gen2)
                    cw |= 1u << 15;                   /* colour A opaque */
            } else {
                unsigned ar = (unsigned)(a->v[0] * 15.0f / 255.0f + 0.5f);
                unsigned ag = (unsigned)(a->v[1] * 15.0f / 255.0f + 0.5f);
                unsigned ab = (unsigned)(a->v[2] * 7.0f / 255.0f + 0.5f);
                unsigned aa = (unsigned)(a->v[3] * 7.0f / 255.0f + 0.5f);
                unsigned br = (unsigned)(b->v[0] * 15.0f / 255.0f + 0.5f);
                unsigned bg = (unsigned)(b->v[1] * 15.0f / 255.0f + 0.5f);
                unsigned bb = (unsigned)(b->v[2] * 15.0f / 255.0f + 0.5f);
                unsigned ba = (unsigned)(b->v[3] * 7.0f / 255.0f + 0.5f);
                if (ar > 15) ar = 15;
                if (ag > 15) ag = 15;
                if (ab > 7) ab = 7;
                if (aa > 7) aa = 7;
                if (br > 15) br = 15;
                if (bg > 15) bg = 15;
                if (bb > 15) bb = 15;
                if (ba > 7) ba = 7;
                cw |= (ba << 28) | (br << 24) | (bg << 20) | (bb << 16);
                cw |= (aa << 12) | (ar << 8) | (ag << 4) | (ab << 1);
                /* bit 15 stays 0: colour A translucent (PVRTC1) / H = 0 (PVRTC2) */
            }

            for (y = 0; y < c.bh; ++y) {
                for (x = 0; x < c.bw; ++x) {
                    int px = X * c.bw + x, py = Y * c.bh + y;
                    int code = 0;
                    if (px < c.w && py < c.h)
                        code = c.mod[(size_t)py * (size_t)c.w + (size_t)px];
                    if (c.bpp == 2) {
                        if (code)
                            modbits |= 1u << (c.bw * y + x);
                    } else {
                        modbits |= (uint32_t)code << (2 * (c.bw * y + x));
                    }
                }
            }

            {
                uint64_t word = ((uint64_t)cw << 32) | (uint64_t)modbits;
                int index = c.gen2 ? (Y * c.ww + X) : pvrtc_morton(X, Y, c.ww, c.wh);
                pvrtc_store_u64le(out + 8 * (size_t)index, word);
            }
        }
    }

    free(c.a);
    free(c.b);
    free(c.opaque);
    free(c.mod);
    free((void *)c.pw);
    return 0;
}
