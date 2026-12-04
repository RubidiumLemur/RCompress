/* Format helpers, mip sizing and the sRGB transfer functions.
 * SPDX-License-Identifier: MIT */
#include <math.h>

#include "pvrtc_internal.h"

unsigned pvrtc_format_bpp(pvrtc_format fmt)
{
    switch (fmt) {
    case PVRTC_FORMAT_1_2BPP_RGB:
    case PVRTC_FORMAT_1_2BPP_RGBA:
    case PVRTC_FORMAT_2_2BPP:
        return 2;
    default:
        return 4;
    }
}

unsigned pvrtc_format_generation(pvrtc_format fmt)
{
    return (fmt == PVRTC_FORMAT_2_2BPP || fmt == PVRTC_FORMAT_2_4BPP) ? 2u : 1u;
}

int pvrtc_format_has_alpha(pvrtc_format fmt)
{
    return fmt == PVRTC_FORMAT_1_2BPP_RGBA || fmt == PVRTC_FORMAT_1_4BPP_RGBA ||
           fmt == PVRTC_FORMAT_2_2BPP || fmt == PVRTC_FORMAT_2_4BPP;
}

const char *pvrtc_format_name(pvrtc_format fmt)
{
    switch (fmt) {
    case PVRTC_FORMAT_1_2BPP_RGB:  return "PVRTC1 2bpp RGB";
    case PVRTC_FORMAT_1_2BPP_RGBA: return "PVRTC1 2bpp RGBA";
    case PVRTC_FORMAT_1_4BPP_RGB:  return "PVRTC1 4bpp RGB";
    case PVRTC_FORMAT_1_4BPP_RGBA: return "PVRTC1 4bpp RGBA";
    case PVRTC_FORMAT_2_2BPP:      return "PVRTC2 2bpp";
    case PVRTC_FORMAT_2_4BPP:      return "PVRTC2 4bpp";
    default:                       return "unknown";
    }
}

int pvrtc_format_valid(unsigned fmt)
{
    return fmt <= (unsigned)PVRTC_FORMAT_2_4BPP;
}

int pvrtc_dimensions_valid(unsigned width, unsigned height)
{
    /* PVRTC needs at least a 2x2 word grid, which the size functions round
     * up to.  Larger textures are rejected so that the byte counts below
     * cannot overflow. */
    return width >= 1u && height >= 1u && width <= PVRTC_MAX_DIMENSION &&
           height <= PVRTC_MAX_DIMENSION;
}

size_t pvrtc_encoded_size(pvrtc_format fmt, unsigned width, unsigned height)
{
    unsigned bpp, bw, ww, wh;

    if (!pvrtc_format_valid((unsigned)fmt))
        return 0;
    bpp = pvrtc_format_bpp(fmt);
    bw = bpp == 2 ? 8u : 4u;
    if (!pvrtc_dimensions_valid(width, height))
        return 0;
    ww = (width + bw - 1u) / bw;
    wh = (height + 3u) / 4u;
    if (ww < 2u)
        ww = 2u;
    if (wh < 2u)
        wh = 2u;
    return (size_t)ww * (size_t)wh * 8u;
}

size_t pvrtc_mip_size(pvrtc_format fmt, unsigned width, unsigned height,
                      unsigned level)
{
    unsigned max_level = 0;
    unsigned largest = width > height ? width : height;

    while ((largest >> (max_level + 1)) != 0u)
        ++max_level;
    if (level > max_level)
        level = max_level;
    largest = width >> level;
    if (largest == 0u)
        largest = 1u;
    {
        unsigned h = height >> level;
        if (h == 0u)
            h = 1u;
        return pvrtc_encoded_size(fmt, largest, h);
    }
}

int pvrtc_downsample(const uint8_t *src, unsigned sw, unsigned sh,
                     uint8_t *dst, unsigned dw, unsigned dh)
{
    unsigned x, y;

    if (!src || !dst || sw == 0 || sh == 0 || dw == 0 || dh == 0)
        return 1;
    if (dw > PVRTC_MAX_DIMENSION || dh > PVRTC_MAX_DIMENSION)
        return 1;
    for (y = 0; y < dh; ++y) {
        unsigned y0 = (unsigned)((uint64_t)y * sh / dh);
        unsigned y1 = (unsigned)((uint64_t)(y + 1) * sh / dh);
        if (y1 <= y0) y1 = y0 + 1;
        if (y1 > sh) y1 = sh;
        for (x = 0; x < dw; ++x) {
            unsigned x0 = (unsigned)((uint64_t)x * sw / dw);
            unsigned x1 = (unsigned)((uint64_t)(x + 1) * sw / dw);
            unsigned acc[4] = {0, 0, 0, 0};
            unsigned count = 0, i, xx, yy;
            if (x1 <= x0) x1 = x0 + 1;
            if (x1 > sw) x1 = sw;
            for (yy = y0; yy < y1; ++yy) {
                for (xx = x0; xx < x1; ++xx) {
                    const uint8_t *p = src + ((size_t)yy * sw + xx) * 4;
                    for (i = 0; i < 4; ++i)
                        acc[i] += p[i];
                    ++count;
                }
            }
            for (i = 0; i < 4; ++i)
                dst[((size_t)y * dw + x) * 4 + i] =
                    (uint8_t)((acc[i] + count / 2) / count);
        }
    }
    return 0;
}

uint8_t pvrtc_srgb_to_linear8(uint8_t v)
{
    double c = (double)v / 255.0;
    double s = c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4);
    int out = (int)(s * 255.0 + 0.5);
    return (uint8_t)(out < 0 ? 0 : (out > 255 ? 255 : out));
}

uint8_t pvrtc_linear_to_srgb8(uint8_t v)
{
    /* Closed form, matching what PVRTexTool uses when it writes a decoded
     * image.  An 8-bit sRGB -> linear -> sRGB round trip is not exactly
     * idempotent (the table is not injective in the dark end, and the two
     * closed forms round differently); values come back within one unit. */
    double c = (double)v / 255.0;
    double s = c <= 0.0031308 ? 12.92 * c : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
    int out = (int)(s * 255.0 + 0.5);
    return (uint8_t)(out < 0 ? 0 : (out > 255 ? 255 : out));
}
