/* Shared internals for the RCompress PVRTC codec.
 * SPDX-License-Identifier: MIT */
#ifndef RCOMPRESS_PVRTC_INTERNAL_H
#define RCOMPRESS_PVRTC_INTERNAL_H

#include <stdint.h>
#include "pvrtc.h"

typedef struct pvrtc_colour {
    uint8_t r, g, b; /* 5-bit channel values (0..31) */
    uint8_t a;       /* 4-bit alpha (0..15) */
} pvrtc_colour;

/* PVRTC_MAX_DIMENSION is public (pvrtc.h); the size helpers and the
 * container reader reject anything larger. */

/* Non-zero when the dimensions are usable by the size helpers and codecs. */
int pvrtc_dimensions_valid(unsigned width, unsigned height);

static const int pvrtc_rep_vals[4] = {0, 3, 5, 8};     /* standard bilinear  */

static const int pvrtc_punch_vals[4] = {0, 4, 4, 8};   /* punch-through      */

static inline int pvrtc_floor_div(int a, int b)
{
    int q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0)))
        --q;
    return q;
}

/* Reflected Morton order used by PVRTC1 (spec 24.3). */
static inline int pvrtc_morton(int X, int Y, int ww, int wh)
{
    int min_dim = ww <= wh ? ww : wh;
    int offset = 0, shift = 0, mask;
    for (mask = 1; mask < min_dim; mask <<= 1) {
        offset |= ((Y & mask) | ((X & mask) << 1)) << shift;
        ++shift;
    }
    offset |= ((X | Y) >> shift) << (shift * 2);
    return offset;
}

/* 4 -> 5 bit expansion by bit replication. */
static inline unsigned pvrtc_e4to5(unsigned c) { return (c << 1) | (c >> 3); }
/* 3 -> 5 bit expansion by bit replication. */
static inline unsigned pvrtc_e3to5(unsigned c) { return (c << 2) | (c >> 1); }
/* 3 -> 4 bit expansion, zero padded (colour A / PVRTC1 colour B). */
static inline unsigned pvrtc_e3to4(unsigned c) { return c << 1; }

/* Raw 5-bit / 4-bit channel -> 8-bit UNORM by bit replication. */
static inline unsigned pvrtc_expand5(unsigned v) { return (v << 3) | (v >> 2); }
static inline unsigned pvrtc_expand4(unsigned v) { return (v << 4) | v; }

/* 5.4 fixed point -> 8-bit UNORM. */
/* 4.4 fixed point -> 8-bit UNORM. */
static inline unsigned pvrtc_to8_4(unsigned c) { return c + (c >> 4); }

static inline unsigned pvrtc_clamp_u8(int v)
{
    return (unsigned)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

/* Colour A occupies bits 46..33 of the 64-bit word: 14 bits, with bit 47 or
 * bit 63 (PVRTC2) acting as the opacity flag and bit 32 as the M flag. */
static inline pvrtc_colour pvrtc_unpack_colour_a(uint32_t cw, int gen2)
{
    pvrtc_colour c;
    unsigned opaque = gen2 ? ((cw >> 31) & 1u) : ((cw >> 15) & 1u);
    if (opaque) {
        c.r = (uint8_t)((cw >> 10) & 0x1fu);
        c.g = (uint8_t)((cw >> 5) & 0x1fu);
        c.b = (uint8_t)pvrtc_e4to5((cw >> 1) & 0xfu);
        c.a = 15;
    } else {
        c.r = (uint8_t)pvrtc_e4to5((cw >> 8) & 0xfu);
        c.g = (uint8_t)pvrtc_e4to5((cw >> 4) & 0xfu);
        c.b = (uint8_t)pvrtc_e3to5((cw >> 1) & 0x7u);
        c.a = (uint8_t)pvrtc_e3to4((cw >> 12) & 0x7u);
    }
    return c;
}

/* Colour B occupies bits 62..48 of the 64-bit word (15 bits). */
static inline pvrtc_colour pvrtc_unpack_colour_b(uint32_t cw, int gen2)
{
    pvrtc_colour c;
    if ((cw >> 31) & 1u) {
        c.r = (uint8_t)((cw >> 26) & 0x1fu);
        c.g = (uint8_t)((cw >> 21) & 0x1fu);
        c.b = (uint8_t)((cw >> 16) & 0x1fu);
        c.a = 15;
    } else {
        unsigned a3 = (cw >> 28) & 0x7u;
        c.r = (uint8_t)pvrtc_e4to5((cw >> 24) & 0xfu);
        c.g = (uint8_t)pvrtc_e4to5((cw >> 20) & 0xfu);
        c.b = (uint8_t)pvrtc_e4to5((cw >> 16) & 0xfu);
        /* PVRTC2 pads colour B's 3-bit alpha with a one (spec 24.4). */
        c.a = (uint8_t)((a3 << 1) | (gen2 ? 1u : 0u));
    }
    return c;
}

static inline void pvrtc_store_u64le(uint8_t *p, uint64_t v)
{
    int i;
    for (i = 0; i < 8; ++i)
        p[i] = (uint8_t)(v >> (8 * i));
}

static inline uint64_t pvrtc_load_u64le(const uint8_t *p)
{
    uint64_t v = 0;
    int i;
    for (i = 0; i < 8; ++i)
        v |= (uint64_t)p[i] << (8 * i);
    return v;
}

static inline void pvrtc_store_u32le(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static inline uint32_t pvrtc_load_u32le(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

#endif /* RCOMPRESS_PVRTC_INTERNAL_H */
