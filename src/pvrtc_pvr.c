/* PVR v3 container reader/writer.
 *
 * Layout (all fields little endian):
 *   0  'P' 'V' 'R' 0x03
 *   4  flags (u32)
 *   8  pixel format (u64; low 32 bits hold the compressed format enum)
 *   16 colour space (u32; 0 = lRGB, 1 = sRGB)
 *   20 channel type (u32; 0 = UNorm)
 *   24 height (u32)
 *   28 width (u32)
 *   32 depth (u32)
 *   36 surface count (u32)
 *   40 face count (u32)
 *   44 mipmap count (u32)
 *   48 metadata size (u32)
 *   52 metadata, then face-major / mip-minor texture data
 *
 * The reader treats the file as untrusted input: every count is bounded and
 * every size is checked before it is used.
 *
 * SPDX-License-Identifier: MIT */
#include <string.h>

#include "pvrtc_internal.h"

#define PVR3_HEADER_SIZE 52u
#define PVR3_META_SIZE 16u
#define PVR3_MAX_MIPS 32u

size_t pvrtc_pvr_payload_size(unsigned format, unsigned width, unsigned height,
                              unsigned mip_count, unsigned face_count)
{
    pvrtc_format fmt = (pvrtc_format)format;
    size_t total = 0;
    unsigned level;

    if (!pvrtc_format_valid(format) ||
        !pvrtc_dimensions_valid(width, height) || mip_count == 0 ||
        mip_count > PVR3_MAX_MIPS ||
        (face_count != 1 && face_count != 6))
        return 0;
    for (level = 0; level < mip_count; ++level) {
        size_t level_size = pvrtc_mip_size(fmt, width, height, level);
        if (level_size == 0)
            return 0;
        total += level_size;
    }
    return total * face_count;
}

size_t pvrtc_pvr_mip_offset(unsigned format, unsigned width, unsigned height,
                            unsigned mip_count, unsigned level)
{
    pvrtc_format fmt = (pvrtc_format)format;
    size_t off = 0;
    unsigned i;

    if (!pvrtc_format_valid(format) ||
        !pvrtc_dimensions_valid(width, height) || mip_count == 0 ||
        mip_count > PVR3_MAX_MIPS)
        return 0;
    if (level >= mip_count)
        level = mip_count - 1;
    for (i = 0; i < level; ++i)
        off += pvrtc_mip_size(fmt, width, height, i);
    return off;
}

static void put_u32(uint8_t *p, uint32_t v) { pvrtc_store_u32le(p, v); }

size_t pvrtc_pvr_write(const pvrtc_pvr *tex, uint8_t *out, size_t cap)
{
    size_t payload, total;
    unsigned mips, faces;

    if (!tex)
        return 0;
    mips = tex->mip_count ? tex->mip_count : 1u;
    faces = tex->face_count ? tex->face_count : 1u;
    payload = pvrtc_pvr_payload_size(tex->format, tex->width, tex->height, mips,
                                     faces);
    if (payload == 0)
        return 0;
    total = PVR3_HEADER_SIZE + PVR3_META_SIZE + payload;
    if (!out)
        return total;
    if (cap < total)
        return 0;
    /* A NULL payload may only be used for the size query above: writing it
     * would leave uninitialised bytes in the file. */
    if (!tex->data || tex->data_size < payload)
        return 0;

    memset(out, 0, PVR3_HEADER_SIZE + PVR3_META_SIZE);
    out[0] = 'P';
    out[1] = 'V';
    out[2] = 'R';
    out[3] = 3;
    put_u32(out + 4, 0);                    /* flags */
    put_u32(out + 8, tex->format);          /* pixel format (low 32 bits) */
    put_u32(out + 12, 0);                   /* high 32 bits of the u64 */
    /* PVRTC payloads are always linear.  PVRTexTool writes 0 here and treats
     * a non-zero value as "the data is already gamma encoded", so writing 1
     * would make its decoder skip the linear-to-sRGB conversion. */
    put_u32(out + 16, 0);
    put_u32(out + 20, 0);                   /* channel type: UNorm */
    put_u32(out + 24, tex->height);
    put_u32(out + 28, tex->width);
    put_u32(out + 32, 1);                   /* depth */
    put_u32(out + 36, 1);                   /* surfaces */
    put_u32(out + 40, faces);
    put_u32(out + 44, mips);
    put_u32(out + 48, PVR3_META_SIZE);

    /* Metadata block, matching what PVRTexTool writes. */
    out[52] = 'P';
    out[53] = 'V';
    out[54] = 'R';
    out[55] = 3;
    put_u32(out + 56, 6);
    put_u32(out + 60, 4);
    put_u32(out + 64, 0);

    if (payload && tex->data)
        memcpy(out + PVR3_HEADER_SIZE + PVR3_META_SIZE, tex->data, payload);
    return total;
}

int pvrtc_pvr_read(const uint8_t *buf, size_t size, pvrtc_pvr *tex)
{
    uint32_t format_lo, format_hi, meta, mips, faces, depth, surfaces;
    size_t payload, offset;

    if (!buf || !tex || size < PVR3_HEADER_SIZE)
        return 1;
    if (!(buf[0] == 'P' && buf[1] == 'V' && buf[2] == 'R'))
        return 1;
    if (buf[3] != 3)
        return 2; /* only PVR v3 containers are supported */

    memset(tex, 0, sizeof(*tex));
    format_lo = pvrtc_load_u32le(buf + 8);
    format_hi = pvrtc_load_u32le(buf + 12);
    tex->colour_space = pvrtc_load_u32le(buf + 16);
    tex->height = pvrtc_load_u32le(buf + 24);
    tex->width = pvrtc_load_u32le(buf + 28);
    depth = pvrtc_load_u32le(buf + 32);
    surfaces = pvrtc_load_u32le(buf + 36);
    faces = pvrtc_load_u32le(buf + 40);
    mips = pvrtc_load_u32le(buf + 44);
    meta = pvrtc_load_u32le(buf + 48);

    /* Reject anything outside what this library implements instead of
     * decoding garbage: other pixel formats, absurd counts, or sizes whose
     * byte counts could overflow. */
    if (format_hi != 0u || !pvrtc_format_valid(format_lo))
        return 3;
    tex->format = format_lo;
    if (!pvrtc_dimensions_valid(tex->width, tex->height))
        return 1;
    if (mips == 0u)
        mips = 1u;
    if (mips > PVR3_MAX_MIPS)
        return 1;
    if (faces == 0u)
        faces = 1u;
    if (faces != 1u && faces != 6u)
        return 1;
    if (depth == 0u)
        depth = 1u;
    if (depth != 1u)
        return 1;
    if (surfaces == 0u)
        surfaces = 1u;
    if (surfaces != 1u)
        return 1;

    offset = PVR3_HEADER_SIZE + (size_t)meta;
    if (offset > size)
        return 1;
    payload = pvrtc_pvr_payload_size(tex->format, tex->width, tex->height, mips,
                                     faces);
    if (payload == 0)
        return 1;
    if (payload > size - offset)
        return 1;

    tex->mip_count = mips;
    tex->face_count = faces;
    tex->data = buf + offset;
    tex->data_size = payload;
    return 0;
}
