#if defined(_MSC_VER) && !defined(_CRT_SECURE_NO_WARNINGS)
#define _CRT_SECURE_NO_WARNINGS
#endif

/* pvrtc - command line front end for the RCompress PVRTC codec.
 * SPDX-License-Identifier: MIT */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pvrtc.h"
#include "pvrtc_image.h"

static void usage(FILE *f)
{
    fprintf(f,
        "pvrtc %d.%d.%d - clean-room PVRTC / PVRTC2 codec\n"
        "\n"
        "usage:\n"
        "  pvrtc encode <in.png> <out.pvr> [options]\n"
        "  pvrtc decode <in.pvr> <out.png> [options]\n"
        "  pvrtc info   <in.pvr>\n"
        "  pvrtc selftest\n"
        "  pvrtc --version\n"
        "\n"
        "encode options:\n"
        "  -f, --format <fmt>   compressed format (default pvrtc1-4-rgba)\n"
        "      --mips <n|full>  mip levels to generate (default 1, 'full' = chain)\n"
        "      --linear         do not apply the sRGB transfer curve\n"
        "      --fast           fewer refinement passes (quicker, lower quality)\n"
        "\n"
        "decode options:\n"
        "  -l, --level <n>      mip level to decode (default 0)\n"
        "      --linear         leave output in linear space (no sRGB encoding)\n"
        "      --hard           enable PVRTC2 hard transition modes\n"
        "\n"
        "formats:\n"
        "  pvrtc1-2-rgb  pvrtc1-2-rgba  pvrtc1-4-rgb  pvrtc1-4-rgba\n"
        "  pvrtc2-2      pvrtc2-4\n"
        "  (aliases such as PVRTCI_2BPP_RGB and PVRTCII_4BPP are accepted)\n"
        "\n"
        "inputs are PNG, JPEG, BMP or TGA images with up to 16-bit channels;\n"
        "outputs are PNG (decode) and PVR v3 (encode)\n"
        "\n"
        "exit status: 0 success, 1 codec or file error, 2 usage error\n",
        PVRTC_VERSION_MAJOR, PVRTC_VERSION_MINOR, PVRTC_VERSION_PATCH);
}

/* Strict decimal parse: digits only, no sign, no spaces, fits in unsigned. */
static int parse_uint(const char *s, unsigned *out)
{
    unsigned long v;
    char *end = NULL;

    if (!s || !out || s[0] < '0' || s[0] > '9')
        return 0;
    v = strtoul(s, &end, 10);
    if (end == s || *end != '\0' || v > 0xffffffffUL)
        return 0;
    *out = (unsigned)v;
    return 1;
}

static void normalise(const char *s, char *out, size_t cap)
{
    size_t n = 0;
    while (*s && n + 1 < cap) {
        unsigned char c = (unsigned char)*s++;
        if (isalnum(c))
            out[n++] = (char)tolower(c);
    }
    out[n] = '\0';
}

static int parse_format(const char *s, pvrtc_format *fmt)
{
    static const struct {
        const char *key;
        pvrtc_format fmt;
    } table[] = {
        {"pvrtci2bpprgb", PVRTC_FORMAT_1_2BPP_RGB},
        {"pvrtc12rgb", PVRTC_FORMAT_1_2BPP_RGB},
        {"pvrtc12bpprgb", PVRTC_FORMAT_1_2BPP_RGB},
        {"pvrtc12rgba", PVRTC_FORMAT_1_2BPP_RGBA},
        {"pvrtc14rgb", PVRTC_FORMAT_1_4BPP_RGB},
        {"pvrtc14rgba", PVRTC_FORMAT_1_4BPP_RGBA},
        {"pvrtc2", PVRTC_FORMAT_2_4BPP},
        {"pvrtc12bpp", PVRTC_FORMAT_1_2BPP_RGB},
        {"pvrtci2bpprgba", PVRTC_FORMAT_1_2BPP_RGBA},
        {"pvrtc12bpprgba", PVRTC_FORMAT_1_2BPP_RGBA},
        {"pvrtci4bpprgb", PVRTC_FORMAT_1_4BPP_RGB},
        {"pvrtc14bpprgb", PVRTC_FORMAT_1_4BPP_RGB},
        {"pvrtc14bpp", PVRTC_FORMAT_1_4BPP_RGB},
        {"pvrtci4bpprgba", PVRTC_FORMAT_1_4BPP_RGBA},
        {"pvrtc14bpprgba", PVRTC_FORMAT_1_4BPP_RGBA},
        {"pvrtcii2bpp", PVRTC_FORMAT_2_2BPP},
        {"pvrtc22bpp", PVRTC_FORMAT_2_2BPP},
        {"pvrtc22", PVRTC_FORMAT_2_2BPP},
        {"pvrtcii4bpp", PVRTC_FORMAT_2_4BPP},
        {"pvrtc24bpp", PVRTC_FORMAT_2_4BPP},
        {"pvrtc24", PVRTC_FORMAT_2_4BPP},
    };
    char key[64];
    size_t i;

    if (!s || !fmt)
        return 0;
    normalise(s, key, sizeof(key));
    for (i = 0; i < sizeof(table) / sizeof(table[0]); ++i) {
        if (strcmp(key, table[i].key) == 0) {
            *fmt = table[i].fmt;
            return 1;
        }
    }
    /* Accept a plain numeric enum value too. */
    if (key[0] >= '0' && key[0] <= '5' && key[1] == '\0') {
        *fmt = (pvrtc_format)(key[0] - '0');
        return 1;
    }
    return 0;
}

static int is_pow2u(unsigned v)
{
    return v && !(v & (v - 1));
}

static void srgb_to_linear(uint8_t *rgba, size_t pixels)
{
    size_t i;
    for (i = 0; i < pixels; ++i) {
        rgba[i * 4 + 0] = pvrtc_srgb_to_linear8(rgba[i * 4 + 0]);
        rgba[i * 4 + 1] = pvrtc_srgb_to_linear8(rgba[i * 4 + 1]);
        rgba[i * 4 + 2] = pvrtc_srgb_to_linear8(rgba[i * 4 + 2]);
    }
}

static void linear_to_srgb(uint8_t *rgba, size_t pixels)
{
    size_t i;
    for (i = 0; i < pixels; ++i) {
        rgba[i * 4 + 0] = pvrtc_linear_to_srgb8(rgba[i * 4 + 0]);
        rgba[i * 4 + 1] = pvrtc_linear_to_srgb8(rgba[i * 4 + 1]);
        rgba[i * 4 + 2] = pvrtc_linear_to_srgb8(rgba[i * 4 + 2]);
    }
}


static int write_pvr(const char *path, pvrtc_format fmt, unsigned w, unsigned h,
                     unsigned levels, const uint8_t *payload,
                     size_t payload_size)
{
    pvrtc_pvr tex;
    size_t need;
    uint8_t *file;
    FILE *f;

    memset(&tex, 0, sizeof(tex));
    tex.width = w;
    tex.height = h;
    tex.format = (unsigned)fmt;
    tex.mip_count = levels;
    tex.face_count = 1;
    tex.data = payload;
    tex.data_size = payload_size;
    need = pvrtc_pvr_write(&tex, NULL, 0);
    file = (uint8_t *)malloc(need);
    if (!file)
        return 1;
    if (pvrtc_pvr_write(&tex, file, need) != need) {
        free(file);
        return 1;
    }
    f = fopen(path, "wb");
    if (!f) {
        free(file);
        return 2;
    }
    if (fwrite(file, 1, need, f) != need) {
        fclose(f);
        free(file);
        return 2;
    }
    fclose(f);
    free(file);
    return 0;
}

static int cmd_encode(int argc, char **argv)
{
    const char *in, *out;
    pvrtc_format fmt = PVRTC_FORMAT_1_4BPP_RGBA;
    unsigned want_levels = 1;
    int full_mips = 0, linear = 0, fast = 0, i;
    unsigned char *img = NULL;
    unsigned w = 0, h = 0, levels, max_levels;
    uint8_t **mips = NULL;
    unsigned *mw = NULL, *mh = NULL;
    uint8_t *payload = NULL;
    size_t payload_size = 0, offset = 0;
    unsigned level;
    int rc;

    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    in = argv[0];
    out = argv[1];
    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout);
            return 0;
        }
        if (strcmp(argv[i], "-f") == 0 || strcmp(argv[i], "--format") == 0) {
            if (i + 1 >= argc) {
                fprintf(stderr, "pvrtc: --format needs a value\n");
                return 2;
            }
            if (!parse_format(argv[++i], &fmt)) {
                fprintf(stderr,
                        "pvrtc: unknown format '%s' (see --help for the list)\n",
                        argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "--mips") == 0) {
            const char *v;
            unsigned n;
            if (i + 1 >= argc) {
                fprintf(stderr, "pvrtc: --mips needs a value\n");
                return 2;
            }
            v = argv[++i];
            if (strcmp(v, "full") == 0) {
                full_mips = 1;
            } else if (!parse_uint(v, &n) || n < 1 || n > 32) {
                fprintf(stderr,
                        "pvrtc: --mips needs 'full' or a level count from 1 "
                        "to 32, not '%s'\n", v);
                return 2;
            } else {
                want_levels = n;
            }
        } else if (strcmp(argv[i], "--linear") == 0) {
            linear = 1;
        } else if (strcmp(argv[i], "--fast") == 0) {
            fast = 1;
        } else {
            fprintf(stderr, "pvrtc: unknown option '%s' (see --help)\n",
                    argv[i]);
            return 2;
        }
    }

    if (pvrtc_image_load(in, &img, &w, &h) != 0) {
        fprintf(stderr, "pvrtc: cannot read image '%s'\n", in);
        return 1;
    }
    if (pvrtc_format_generation(fmt) == 1 && (!is_pow2u(w) || !is_pow2u(h))) {
        fprintf(stderr,
                "pvrtc: PVRTC1 needs power-of-two dimensions (got %ux%u)\n", w,
                h);
        free(img);
        return 1;
    }
    if (pvrtc_encoded_size(fmt, w, h) == 0) {
        fprintf(stderr, "pvrtc: unsupported image size %ux%u\n", w, h);
        free(img);
        return 1;
    }
    if (!pvrtc_format_has_alpha(fmt)) {
        size_t p;
        for (p = 0; p < (size_t)w * h; ++p)
            img[p * 4 + 3] = 255;
    }
    if (!linear)
        srgb_to_linear(img, (size_t)w * h);

    max_levels = 1;
    while ((1u << max_levels) <= (w > h ? w : h))
        ++max_levels;
    levels = full_mips ? max_levels : want_levels;
    if (levels < 1) levels = 1;
    if (levels > max_levels) levels = max_levels;

    mips = (uint8_t **)calloc(levels, sizeof(*mips));
    mw = (unsigned *)calloc(levels, sizeof(*mw));
    mh = (unsigned *)calloc(levels, sizeof(*mh));
    if (!mips || !mw || !mh) {
        free(img); free(mips); free(mw); free(mh);
        return 1;
    }
    mips[0] = img;
    mw[0] = w;
    mh[0] = h;
    for (level = 1; level < levels; ++level) {
        mw[level] = mw[level - 1] > 1 ? mw[level - 1] / 2 : 1;
        mh[level] = mh[level - 1] > 1 ? mh[level - 1] / 2 : 1;
        mips[level] = (uint8_t *)malloc((size_t)mw[level] * mh[level] * 4);
        if (!mips[level]) {
            rc = 1;
            goto done;
        }
        (void)pvrtc_downsample(mips[level - 1], mw[level - 1], mh[level - 1], mips[level],
                   mw[level], mh[level]);
    }

    for (level = 0; level < levels; ++level)
        payload_size += pvrtc_encoded_size(fmt, mw[level], mh[level]);
    payload = (uint8_t *)malloc(payload_size);
    if (!payload) {
        rc = 1;
        goto done;
    }
    for (level = 0; level < levels; ++level) {
        size_t bytes = pvrtc_encoded_size(fmt, mw[level], mh[level]);
        int err = pvrtc_encode(fmt, mips[level], mw[level], mh[level],
                               payload + offset,
                               fast ? 0u : PVRTC_ENCODE_HIGH_QUALITY);
        if (err) {
            fprintf(stderr, "pvrtc: encode failed at level %u (error %d)\n",
                    level, err);
            rc = 1;
            goto done;
        }
        offset += bytes;
    }

    rc = write_pvr(out, fmt, w, h, levels, payload, payload_size);
    if (rc != 0) {
        fprintf(stderr, "pvrtc: cannot write '%s'\n", out);
        rc = 1;
        goto done;
    }
    printf("encoded %s (%ux%u) -> %s, %u mip%s, %zu bytes\n", in, w, h, out,
           levels, levels == 1 ? "" : "s", payload_size);
    rc = 0;

done:
    for (level = 1; level < levels; ++level)
        free(mips ? mips[level] : NULL);
    free(mips);
    free(mw);
    free(mh);
    free(payload);
    free(img);
    return rc;
}

static int cmd_decode(int argc, char **argv)
{
    const char *in, *out;
    unsigned level = 0;
    int linear = 0, hard = 0, i;
    FILE *f;
    uint8_t *buf = NULL;
    long len;
    pvrtc_pvr tex;
    uint8_t *rgba;
    size_t offset;
    unsigned lw, lh;
    int rc;

    if (argc < 2) {
        usage(stderr);
        return 2;
    }
    in = argv[0];
    out = argv[1];
    for (i = 2; i < argc; ++i) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            usage(stdout);
            return 0;
        }
        if (strcmp(argv[i], "-l") == 0 || strcmp(argv[i], "--level") == 0) {
            const char *v;
            unsigned n;
            if (i + 1 >= argc) {
                fprintf(stderr, "pvrtc: --level needs a value\n");
                return 2;
            }
            v = argv[++i];
            if (!parse_uint(v, &n) || n > 31) {
                fprintf(stderr,
                        "pvrtc: --level needs a mip level from 0 to 31, not "
                        "'%s'\n", v);
                return 2;
            }
            level = n;
        } else if (strcmp(argv[i], "--linear") == 0) {
            linear = 1;
        } else if (strcmp(argv[i], "--hard") == 0) {
            hard = 1;
        } else {
            fprintf(stderr, "pvrtc: unknown option '%s' (see --help)\n",
                    argv[i]);
            return 2;
        }
    }

    f = fopen(in, "rb");
    if (!f) {
        fprintf(stderr, "pvrtc: cannot open '%s'\n", in);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len <= 0) {
        fclose(f);
        fprintf(stderr, "pvrtc: '%s' is empty\n", in);
        return 1;
    }
    buf = (uint8_t *)malloc((size_t)len);
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        free(buf);
        fprintf(stderr, "pvrtc: cannot read '%s'\n", in);
        return 1;
    }
    fclose(f);

    rc = pvrtc_pvr_read(buf, (size_t)len, &tex);
    if (rc != 0) {
        if (rc == 2)
            fprintf(stderr, "pvrtc: '%s' is not a PVR v3 container\n", in);
        else if (rc == 3)
            fprintf(stderr, "pvrtc: '%s' uses a pixel format outside the scope "
                            "of this library\n", in);
        else
            fprintf(stderr, "pvrtc: '%s' is malformed or truncated\n", in);
        free(buf);
        return 1;
    }
    if (level >= tex.mip_count)
        level = tex.mip_count - 1;

    lw = tex.width >> level;
    lh = tex.height >> level;
    if (lw == 0) lw = 1;
    if (lh == 0) lh = 1;
    offset = pvrtc_pvr_mip_offset(tex.format, tex.width, tex.height,
                                  tex.mip_count, level);
    if (offset + pvrtc_encoded_size((pvrtc_format)tex.format, lw, lh) >
        tex.data_size) {
        fprintf(stderr, "pvrtc: '%s' is truncated\n", in);
        free(buf);
        return 1;
    }

    rgba = (uint8_t *)malloc((size_t)lw * lh * 4);
    if (!rgba) {
        free(buf);
        return 1;
    }
    rc = pvrtc_decode_ex((pvrtc_format)tex.format, tex.data + offset, lw, lh,
                         rgba, hard ? PVRTC_DECODE_HARD_TRANSITIONS : 0u);
    if (rc != 0) {
        fprintf(stderr, "pvrtc: decode failed (error %d)\n", rc);
        free(rgba);
        free(buf);
        return 1;
    }
    if (!linear)
        linear_to_srgb(rgba, (size_t)lw * lh);
    if (pvrtc_image_save(out, rgba, lw, lh) != 0) {
        fprintf(stderr, "pvrtc: cannot write '%s'\n", out);
        free(rgba);
        free(buf);
        return 1;
    }
    printf("decoded %s (%s, level %u, %ux%u) -> %s\n", in,
           pvrtc_format_name((pvrtc_format)tex.format), level, lw, lh, out);
    free(rgba);
    free(buf);
    return 0;
}

static int cmd_info(const char *path)
{
    FILE *f = fopen(path, "rb");
    uint8_t *buf = NULL;
    long len;
    pvrtc_pvr tex;
    int rc;

    if (!f) {
        fprintf(stderr, "pvrtc: cannot open '%s'\n", path);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    len = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = (uint8_t *)malloc((size_t)(len > 0 ? len : 1));
    if (!buf || fread(buf, 1, (size_t)len, f) != (size_t)len) {
        fclose(f);
        free(buf);
        return 1;
    }
    fclose(f);
    rc = pvrtc_pvr_read(buf, (size_t)len, &tex);
    if (rc != 0) {
        if (rc == 2)
            fprintf(stderr, "pvrtc: '%s' is not a PVR v3 container\n", path);
        else if (rc == 3)
            fprintf(stderr, "pvrtc: '%s' uses a pixel format outside the scope "
                            "of this library\n", path);
        else
            fprintf(stderr, "pvrtc: '%s' is malformed or truncated\n", path);
        free(buf);
        return 1;
    }
    printf("file:        %s\n", path);
    printf("dimensions:  %ux%u\n", tex.width, tex.height);
    printf("format:      %s (%u)\n",
           tex.format <= (unsigned)PVRTC_FORMAT_2_4BPP
               ? pvrtc_format_name((pvrtc_format)tex.format)
               : "outside library scope",
           tex.format);
    printf("colourspace: %s\n", tex.colour_space ? "sRGB" : "linear");
    printf("mips:        %u\n", tex.mip_count);
    printf("faces:       %u\n", tex.face_count);
    printf("data bytes:  %zu\n", tex.data_size);
    printf("file bytes:  %ld\n", len);
    free(buf);
    return 0;
}

static double psnr_rgba(const uint8_t *a, const uint8_t *b, size_t pixels)
{
    double se = 0.0;
    size_t i;
    for (i = 0; i < pixels * 4; ++i) {
        double d = (double)a[i] - (double)b[i];
        se += d * d;
    }
    if (se == 0.0)
        return 99.0;
    se /= (double)(pixels * 4);
    return 10.0 * (2.0 * log10(255.0) - log10(se));
}

static int cmd_selftest(void)
{
    static const pvrtc_format formats[] = {
        PVRTC_FORMAT_1_2BPP_RGB, PVRTC_FORMAT_1_2BPP_RGBA,
        PVRTC_FORMAT_1_4BPP_RGB, PVRTC_FORMAT_1_4BPP_RGBA,
        PVRTC_FORMAT_2_2BPP,     PVRTC_FORMAT_2_4BPP,
    };
    unsigned w = 64, h = 64, f, x, y;
    uint8_t *src = (uint8_t *)malloc((size_t)w * h * 4);
    int failures = 0;

    if (!src)
        return 1;
    /* Tileable content: PVRTC1 addresses textures circularly, so a pattern
     * that wraps at the borders keeps the measurement free of seam errors. */
    for (y = 0; y < h; ++y) {
        for (x = 0; x < w; ++x) {
            uint8_t *p = src + ((size_t)y * w + x) * 4;
            double ax = 2.0 * 3.14159265358979323846 * (double)x / (double)w;
            double ay = 2.0 * 3.14159265358979323846 * (double)y / (double)h;
            p[0] = (uint8_t)(128.0 + 110.0 * sin(ax));
            p[1] = (uint8_t)(128.0 + 110.0 * sin(ay));
            p[2] = (uint8_t)(128.0 + 110.0 * sin(4.0 * ax));
            p[3] = (uint8_t)(128.0 + 120.0 * sin(ax));
        }
    }
    for (f = 0; f < sizeof(formats) / sizeof(formats[0]); ++f) {
        pvrtc_format fmt = formats[f];
        size_t pixels = (size_t)w * h;
        size_t bytes = pvrtc_encoded_size(fmt, w, h);
        uint8_t *use = (uint8_t *)malloc(pixels * 4);
        uint8_t *enc = (uint8_t *)calloc(1, bytes);
        uint8_t *dec = (uint8_t *)malloc(pixels * 4);
        pvrtc_pvr tex;
        uint8_t *file;
        size_t file_size;
        double psnr;
        int ok = 1;

        if (!use || !enc || !dec) {
            free(use);
            free(enc);
            free(dec);
            failures++;
            continue;
        }
        /* Formats without alpha compare against an opaque copy, exactly as the
         * encoder treats them. */
        memcpy(use, src, pixels * 4);
        if (!pvrtc_format_has_alpha(fmt)) {
            size_t p;
            for (p = 0; p < pixels; ++p)
                use[p * 4 + 3] = 255;
        }
        if (pvrtc_encode(fmt, use, w, h, enc, PVRTC_ENCODE_HIGH_QUALITY) != 0) {
            printf("%-18s encode FAILED\n", pvrtc_format_name(fmt));
            failures++;
            free(use);
            free(enc);
            free(dec);
            continue;
        }
        memset(&tex, 0, sizeof(tex));
        tex.width = w;
        tex.height = h;
        tex.format = (unsigned)fmt;
        tex.mip_count = 1;
        tex.face_count = 1;
        tex.data = enc;
        tex.data_size = bytes;
        file_size = pvrtc_pvr_write(&tex, NULL, 0);
        file = (uint8_t *)malloc(file_size);
        if (!file || pvrtc_pvr_write(&tex, file, file_size) != file_size) {
            printf("%-18s container FAILED\n", pvrtc_format_name(fmt));
            failures++;
            free(file);
            free(enc);
            free(dec);
            free(use);
            continue;
        }
        {
            pvrtc_pvr back;
            if (pvrtc_pvr_read(file, file_size, &back) != 0 ||
                back.width != w || back.height != h ||
                back.format != (unsigned)fmt || back.data_size != bytes) {
                ok = 0;
            }
        }
        if (pvrtc_decode(fmt, enc, w, h, dec) != 0)
            ok = 0;
        psnr = psnr_rgba(use, dec, pixels);
        if (psnr < 22.0)
            ok = 0;
        printf("%-18s %s   %6.2f dB  %zu bytes\n", pvrtc_format_name(fmt),
               ok ? "ok  " : "FAIL", psnr, bytes);
        if (!ok)
            failures++;
        free(file);
        free(enc);
        free(dec);
        free(use);
    }
    free(src);
    printf("%s\n", failures ? "selftest FAILED" : "selftest passed");
    return failures ? 1 : 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        usage(stdout);
        return 0;
    }
    if (strcmp(argv[1], "-V") == 0 || strcmp(argv[1], "--version") == 0) {
        printf("pvrtc %s (RCompress)\n", PVRTC_VERSION_STRING);
        return 0;
    }
    if (strcmp(argv[1], "encode") == 0)
        return cmd_encode(argc - 2, argv + 2);
    if (strcmp(argv[1], "decode") == 0)
        return cmd_decode(argc - 2, argv + 2);
    if (strcmp(argv[1], "info") == 0) {
        if (argc < 3) {
            usage(stderr);
            return 2;
        }
        return cmd_info(argv[2]);
    }
    if (strcmp(argv[1], "selftest") == 0)
        return cmd_selftest();
    if (strcmp(argv[1], "-h") == 0 || strcmp(argv[1], "--help") == 0) {
        usage(stdout);
        return 0;
    }
    fprintf(stderr, "pvrtc: unknown command '%s'\n\n", argv[1]);
    usage(stderr);
    return 2;
}
