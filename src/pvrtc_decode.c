/* PVRTC / PVRTC2 decoder.
 * Written from the Khronos Data Format Specification, chapter 24.
 * SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>

#include "pvrtc_internal.h"

typedef struct dec_ctx {
    const uint8_t *data;
    int ww, wh;          /* word grid */
    int bw, bh;          /* texels per word */
    int bpp;
    int gen2;
    pvrtc_colour *ca;    /* colour A per word */
    pvrtc_colour *cb;    /* colour B per word */
} dec_ctx;

static int word_index(const dec_ctx *c, int X, int Y)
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
    return pvrtc_morton(X, Y, c->ww, c->wh);
}

static uint64_t word_at(const dec_ctx *c, int X, int Y)
{
    return pvrtc_load_u64le(c->data + 8 * (size_t)word_index(c, X, Y));
}

static pvrtc_colour get_a(const dec_ctx *c, int X, int Y)
{
    return c->ca[word_index(c, X, Y)];
}

static pvrtc_colour get_b(const dec_ctx *c, int X, int Y)
{
    return c->cb[word_index(c, X, Y)];
}

/* Raw 2-bit modulation code of a stored texel, for PVRTC 2bpp with M = 1. */
static int stored2(const dec_ctx *c, int x, int y)
{
    int XM = pvrtc_floor_div(x, c->bw);
    int YM = pvrtc_floor_div(y, c->bh);
    int xo = x - XM * c->bw;
    int yo = y - YM * c->bh;
    uint32_t mb = (uint32_t)word_at(c, XM, YM);
    int k = (yo >> 1) * 4 + (xo >> 1);

    if (xo == 0 && yo == 0)
        return (mb >> 1) & 1 ? 3 : 0;      /* single duplicated bit */
    if (xo == 4 && yo == 2)
        return (mb >> 21) & 1 ? 3 : 0;     /* centre texel */
    return (int)((mb >> (2 * k)) & 3u);
}

static void upscale(const int *sum, int bpp, int *out)
{
    int i;
    if (bpp == 2) {
        for (i = 0; i < 3; ++i)
            out[i] = (sum[i] >> 2) + (sum[i] >> 7);
        out[3] = (sum[3] >> 1) + (sum[3] >> 5);
    } else {
        for (i = 0; i < 3; ++i)
            out[i] = (sum[i] >> 1) + (sum[i] >> 6);
        out[3] = (int)pvrtc_to8_4((unsigned)sum[3]);
    }
}

static void bilinear_colours(const dec_ctx *c, int x, int y, int *ia, int *ib)
{
    int XL = pvrtc_floor_div(x - c->bw / 2, c->bw);
    int YL = pvrtc_floor_div(y - c->bh / 2, c->bh);
    int xr = (x - c->bw / 2) - c->bw * XL;
    int yr = (y - c->bh / 2) - c->bh * YL;
    int sa[4] = {0, 0, 0, 0}, sb[4] = {0, 0, 0, 0};
    int dx, dy;

    for (dy = 0; dy < 2; ++dy) {
        for (dx = 0; dx < 2; ++dx) {
            int wx = dx == 0 ? (c->bw - xr) : xr;
            int wy = dy == 0 ? (c->bh - yr) : yr;
            int w = wx * wy;
            pvrtc_colour a = get_a(c, XL + dx, YL + dy);
            pvrtc_colour b = get_b(c, XL + dx, YL + dy);
            sa[0] += w * a.r; sa[1] += w * a.g; sa[2] += w * a.b; sa[3] += w * a.a;
            sb[0] += w * b.r; sb[1] += w * b.g; sb[2] += w * b.b; sb[3] += w * b.a;
        }
    }
    upscale(sa, c->bpp, ia);
    upscale(sb, c->bpp, ib);
}

/* Modulation weight (0..8) of a texel for PVRTC 2bpp. */
static int mod2_weight(const dec_ctx *c, int x, int y)
{
    int XM = pvrtc_floor_div(x, c->bw);
    int YM = pvrtc_floor_div(y, c->bh);
    uint32_t mb = (uint32_t)word_at(c, XM, YM);
    uint32_t cw = (uint32_t)(word_at(c, XM, YM) >> 32);
    int xo = x - XM * c->bw;
    int yo = y - YM * c->bh;
    int mode = 1;

    if (!(cw & 1u)) {
        /* M = 0: one bit per texel; 0 selects image A, 1 selects image B. */
        return ((mb >> (c->bw * yo + xo)) & 1u) ? 8 : 0;
    }
    if (mb & 1u)
        mode = ((mb >> 20) & 1u) ? 3 : 2;   /* vertical-only / horizontal-only */
    if (((xo ^ yo) & 1) == 0)
        return pvrtc_rep_vals[stored2(c, x, y)];
    if (mode == 1)
        return (pvrtc_rep_vals[stored2(c, x - 1, y)] +
                pvrtc_rep_vals[stored2(c, x + 1, y)] +
                pvrtc_rep_vals[stored2(c, x, y - 1)] +
                pvrtc_rep_vals[stored2(c, x, y + 1)] + 2) / 4;
    if (mode == 2)
        return (pvrtc_rep_vals[stored2(c, x - 1, y)] +
                pvrtc_rep_vals[stored2(c, x + 1, y)] + 1) / 2;
    return (pvrtc_rep_vals[stored2(c, x, y - 1)] +
            pvrtc_rep_vals[stored2(c, x, y + 1)] + 1) / 2;
}

static unsigned mix8(unsigned a, unsigned b, unsigned wa)
{
    return (wa * a + (8u - wa) * b) / 8u;
}

/* Local palette mode of PVRTC2 4bpp (spec 24.4.4). */
static void palette_colour(const dec_ctx *c, int x, int y, int XL, int YL,
                           unsigned md, int *out)
{
    int xr = (x - 2) - 4 * XL;
    int yr = (y - 2) - 4 * YL;
    pvrtc_colour aLL = get_a(c, XL, YL), bLL = get_b(c, XL, YL);
    pvrtc_colour aX1 = get_a(c, XL + 1, YL), bX1 = get_b(c, XL + 1, YL);
    pvrtc_colour aY1 = get_a(c, XL, YL + 1), bY1 = get_b(c, XL, YL + 1);
    pvrtc_colour a11 = get_a(c, XL + 1, YL + 1), b11 = get_b(c, XL + 1, YL + 1);
    pvrtc_colour sel = aLL;
    int use_mix = 0;
    unsigned wa = 8;

    switch (yr) {
    case 0:
        if (md == 0) sel = aLL;
        else if (md == 1) { sel = aLL; use_mix = 1; wa = 5; }
        else if (md == 2) { sel = aLL; use_mix = 1; wa = 3; }
        else sel = xr == 0 ? bLL : bX1;
        break;
    case 1:
        if (md == 0) sel = xr == 3 ? a11 : aLL;
        else if (md == 1) sel = bLL;
        else if (md == 2) sel = xr == 0 ? aY1 : aX1;
        else sel = xr < 2 ? bY1 : bX1;
        break;
    case 2:
        if (md == 0) sel = xr == 3 ? a11 : aLL;
        else if (md == 1) sel = xr < 2 ? bLL : b11;
        else if (md == 2) sel = xr == 3 ? aX1 : aY1;
        else sel = xr < 2 ? bY1 : bX1;
        break;
    default:
        if (md == 0) sel = xr < 2 ? aLL : a11;
        else if (md == 1) sel = xr == 0 ? bLL : b11;
        else if (md == 2) sel = aY1;
        else sel = xr < 3 ? bY1 : bX1;
        break;
    }

    if (use_mix) {
        /* Interpolated entries only exist for xr == 0. */
        out[0] = (int)mix8(pvrtc_expand5(sel.r), pvrtc_expand5(bLL.r), wa);
        out[1] = (int)mix8(pvrtc_expand5(sel.g), pvrtc_expand5(bLL.g), wa);
        out[2] = (int)mix8(pvrtc_expand5(sel.b), pvrtc_expand5(bLL.b), wa);
        out[3] = (int)mix8(pvrtc_expand4(sel.a), pvrtc_expand4(bLL.a), wa);
    } else {
        out[0] = (int)pvrtc_expand5(sel.r);
        out[1] = (int)pvrtc_expand5(sel.g);
        out[2] = (int)pvrtc_expand5(sel.b);
        out[3] = (int)pvrtc_expand4(sel.a);
    }
}

static int decode_image(pvrtc_format fmt, const uint8_t *data, unsigned width,
                        unsigned height, uint8_t *rgba, unsigned flags)
{
    dec_ctx c;
    size_t count;
    int i, x, y;
    const int has_alpha = pvrtc_format_has_alpha(fmt);

    memset(&c, 0, sizeof(c));
    c.bpp = (int)pvrtc_format_bpp(fmt);
    c.gen2 = pvrtc_format_generation(fmt) == 2;
    c.bw = c.bpp == 2 ? 8 : 4;
    c.bh = 4;
    c.ww = (int)((width + (unsigned)c.bw - 1) / (unsigned)c.bw);
    c.wh = (int)((height + 3u) / 4u);
    if (c.ww < 2) c.ww = 2;
    if (c.wh < 2) c.wh = 2;
    c.data = data;
    count = (size_t)c.ww * (size_t)c.wh;
    c.ca = (pvrtc_colour *)malloc(count * sizeof(*c.ca));
    c.cb = (pvrtc_colour *)malloc(count * sizeof(*c.cb));
    if (!c.ca || !c.cb) {
        free(c.ca);
        free(c.cb);
        return 1;
    }
    for (i = 0; i < (int)count; ++i) {
        uint32_t cw = (uint32_t)(pvrtc_load_u64le(data + 8 * (size_t)i) >> 32);
        c.ca[i] = pvrtc_unpack_colour_a(cw, c.gen2);
        c.cb[i] = pvrtc_unpack_colour_b(cw, c.gen2);
    }

    for (y = 0; y < (int)height; ++y) {
        for (x = 0; x < (int)width; ++x) {
            int ia[4], ib[4];
            int XM = x / c.bw, YM = y / c.bh;
            uint64_t w64 = word_at(&c, XM, YM);
            uint32_t cw = (uint32_t)(w64 >> 32);
            int m_flag = (int)(cw & 1u);
            int hard = 0, mode;
            int weight = 0, punch = 0;

            bilinear_colours(&c, x, y, ia, ib);

            if (c.gen2 && (flags & PVRTC_DECODE_HARD_TRANSITIONS)) {
                int HL = pvrtc_floor_div(x - 2, 4);
                int HT = pvrtc_floor_div(y - 2, 4);
                hard = (int)((word_at(&c, HL, HT) >> 47) & 1u);
            }

            if (c.bpp == 4) {
                unsigned md = (unsigned)((w64 >> (2 * (c.bw * (y % c.bh) + (x % c.bw)))) & 3u);
                mode = hard ? (m_flag ? 3 : 2) : (m_flag ? 1 : 0);
                weight = mode == 1 ? pvrtc_punch_vals[md] : pvrtc_rep_vals[md];
                punch = (mode == 1 && md == 2);
            } else {
                /* PVRTC 2bpp has no punch-through mode. */
                mode = hard ? 2 : 0;
                weight = mod2_weight(&c, x, y);
            }

            if (mode == 2) {
                /* Non-interpolated: use the colours of the texel's own word. */
                pvrtc_colour a = get_a(&c, XM, YM), b = get_b(&c, XM, YM);
                ia[0] = (int)pvrtc_expand5(a.r);
                ia[1] = (int)pvrtc_expand5(a.g);
                ia[2] = (int)pvrtc_expand5(a.b);
                ia[3] = (int)pvrtc_expand4(a.a);
                ib[0] = (int)pvrtc_expand5(b.r);
                ib[1] = (int)pvrtc_expand5(b.g);
                ib[2] = (int)pvrtc_expand5(b.b);
                ib[3] = (int)pvrtc_expand4(b.a);
                if (c.bpp == 2) {
                    /* 1bpp selections take the endpoints verbatim. */
                    weight = weight >= 4 ? 8 : 0;
                }
            } else if (mode == 3) {
                unsigned md = (unsigned)((w64 >> (2 * (4 * (y % 4) + (x % 4)))) & 3u);
                int HL = pvrtc_floor_div(x - 2, 4);
                int HT = pvrtc_floor_div(y - 2, 4);
                palette_colour(&c, x, y, HL, HT, md, ia);
                ib[0] = ia[0]; ib[1] = ia[1]; ib[2] = ia[2]; ib[3] = ia[3];
                weight = 8;
                punch = 0;
            }

            for (i = 0; i < 4; ++i) {
                int v = (ia[i] * (8 - weight) + ib[i] * weight) / 8;
                /* Punch-through keeps the 50:50 RGB blend and clears alpha
                 * (spec 24.3/24.4), which is what PVRTexTool's software
                 * decompressor produces for both generations. */
                if (punch && i == 3)
                    v = 0;
                if (i == 3 && !has_alpha)
                    v = 255;
                rgba[((size_t)y * width + (size_t)x) * 4 + (size_t)i] =
                    (uint8_t)pvrtc_clamp_u8(v);
            }
        }
    }

    free(c.ca);
    free(c.cb);
    return 0;
}

int pvrtc_decode_ex(pvrtc_format fmt, const uint8_t *data, unsigned width,
                    unsigned height, uint8_t *rgba, unsigned flags)
{
    if (!data || !rgba)
        return 1;
    if (fmt < PVRTC_FORMAT_1_2BPP_RGB || fmt > PVRTC_FORMAT_2_4BPP)
        return 1;
    if (!pvrtc_dimensions_valid(width, height))
        return 1;
    return decode_image(fmt, data, width, height, rgba, flags);
}

int pvrtc_decode(pvrtc_format fmt, const uint8_t *data, unsigned width,
                 unsigned height, uint8_t *rgba)
{
    /* Default matches PVRTexTool's software decompressor; the PVRTC2 hard
     * transition modes are opt-in through pvrtc_decode_ex(). */
    return pvrtc_decode_ex(fmt, data, width, height, rgba, 0u);
}
