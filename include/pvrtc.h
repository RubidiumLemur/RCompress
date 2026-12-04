/*
 * pvrtc.h - RCompress: PVRTC / PVRTC2 codec (encoder + decoder)
 *
 * Implements the PVRTC 1st and 2nd generation compressed texture formats at
 * 2 and 4 bits per pixel, as specified by the Khronos Data Format
 * Specification, chapter 24 ("PVRTC Compressed Texture Image Formats").
 *
 * This library is an independent implementation.  It contains no code from,
 * and was not derived from, Imagination's PVRTexLib or PVRTexTool binaries.
 *
 * Copyright (c) 2026 RCompress contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef RCOMPRESS_PVRTC_H
#define RCOMPRESS_PVRTC_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Version                                                             */
/* ------------------------------------------------------------------ */

#define PVRTC_VERSION_MAJOR 1
#define PVRTC_VERSION_MINOR 0
#define PVRTC_VERSION_PATCH 0
#define PVRTC_VERSION_STRING "1.0.0"

/* ------------------------------------------------------------------ */
/* Symbol visibility                                                   */
/*                                                                     */
/* A normal (static) build needs no macros.  A shared build is built    */
/* with PVRTC_SHARED defined for the library and every consumer; the    */
/* library target itself additionally defines PVRTC_BUILD_DLL.  CMake    */
/* does this automatically for BUILD_SHARED_LIBS=ON.                    */
/* ------------------------------------------------------------------ */

#if defined(PVRTC_SHARED)
#  if defined(_WIN32) || defined(__CYGWIN__)
#    if defined(PVRTC_BUILD_DLL)
#      define PVRTC_API __declspec(dllexport)
#    else
#      define PVRTC_API __declspec(dllimport)
#    endif
#  elif defined(__GNUC__) || defined(__clang__)
#    define PVRTC_API __attribute__((visibility("default")))
#  else
#    define PVRTC_API
#  endif
#else
#  define PVRTC_API
#endif

/* ------------------------------------------------------------------ */
/* Conventions shared by every function in this header                 */
/*                                                                     */
/*  * Images are 8-bit RGBA, four bytes per pixel, row major, with the  */
/*    first byte being red and the top row first (top-left origin).     */
/*  * Values are linear light (no gamma).  The sRGB helpers at the      */
/*    bottom of this header convert to and from sRGB.                   */
/*  * No function requires a particular buffer alignment.               */
/*  * No function uses global or thread-local state: it is safe to call */
/*    any of them concurrently from several threads on distinct        */
/*    buffers.  (The encoder allocates its working memory per call.)    */
/*  * Error handling is uniform: 0 means success, any other value is a  */
/*    failure.  Functions that report distinct failures document the    */
/*    specific codes.  An invalid argument is always a failure; nothing */
/*    is silently clamped except where documented.                      */
/*  * All functions accept NULL input pointers as invalid arguments     */
/*    unless documented otherwise.                                     */
/* ------------------------------------------------------------------ */

/* ------------------------------------------------------------------ */
/* Formats                                                             */
/* ------------------------------------------------------------------ */

/* Compressed formats.  The numeric values are the PVR v3 pixel-format
 * identifiers used inside .pvr files, so a value read from a container
 * header can be used directly. */
typedef enum pvrtc_format {
    PVRTC_FORMAT_1_2BPP_RGB  = 0, /* PVRTCI_2BPP_RGB  */
    PVRTC_FORMAT_1_2BPP_RGBA = 1, /* PVRTCI_2BPP_RGBA */
    PVRTC_FORMAT_1_4BPP_RGB  = 2, /* PVRTCI_4BPP_RGB  */
    PVRTC_FORMAT_1_4BPP_RGBA = 3, /* PVRTCI_4BPP_RGBA */
    PVRTC_FORMAT_2_2BPP      = 4, /* PVRTCII_2BPP     */
    PVRTC_FORMAT_2_4BPP      = 5  /* PVRTCII_4BPP      */
} pvrtc_format;

/* Decoder options (the `flags` argument of pvrtc_decode_ex). */
enum {
    /* PVRTC2 only: evaluate the "hard transition" modes (non-interpolated
     * and local palette) defined by the specification.  Clear this flag to
     * decode every word with the standard bilinear path, which is what
     * PVRTexTool's software decompressor does.  The encoder in this
     * library never emits hard transitions, so this only affects
     * third-party PVRTC2 data. */
    PVRTC_DECODE_HARD_TRANSITIONS = 1u << 0
};

/* Encoder options (the `flags` argument of pvrtc_encode). */
enum {
    /* Spend extra time refining the low-resolution endpoints: slower,
     * measurably better.  Without it the encoder runs its fast path. */
    PVRTC_ENCODE_HIGH_QUALITY = 1u << 0
};

/* ------------------------------------------------------------------ */
/* Format queries                                                      */
/* ------------------------------------------------------------------ */

/* Number of bits per pixel of a format (2 or 4).  A value outside the six
 * formats above is treated as 4bpp; check pvrtc_format_valid() first if the
 * value comes from the outside world. */
PVRTC_API unsigned pvrtc_format_bpp(pvrtc_format fmt);

/* Non-zero when `fmt` is one of the six formats implemented here.  Useful
 * for validating the pixel-format field of a .pvr file before decoding. */
PVRTC_API int pvrtc_format_valid(unsigned fmt);

/* Generation of a format (1 or 2). */
PVRTC_API unsigned pvrtc_format_generation(pvrtc_format fmt);

/* Non-zero when the format carries an alpha channel. */
PVRTC_API int pvrtc_format_has_alpha(pvrtc_format fmt);

/* Human readable format name, e.g. "PVRTC1 4bpp RGB".  Never NULL; an
 * unknown format returns "unknown". */
PVRTC_API const char *pvrtc_format_name(pvrtc_format fmt);

/* ------------------------------------------------------------------ */
/* Sizes                                                               */
/* ------------------------------------------------------------------ */

/* Largest texture edge accepted by the size helpers, both codecs and the
 * container reader.  It keeps every byte count far away from overflow. */
#define PVRTC_MAX_DIMENSION 65536u

/* Size in bytes of one compressed surface (no mipmaps) for the given
 * dimensions.  Accounts for the minimum 2x2 word grid of PVRTC, which both
 * generations use.  Returns 0 for dimensions outside 1..PVRTC_MAX_DIMENSION
 * and for an unknown format. */
PVRTC_API size_t pvrtc_encoded_size(pvrtc_format fmt, unsigned width,
                                    unsigned height);

/* Size in bytes of mip level `level` of a width x height surface.  `level`
 * is clamped to the last level that still has a texel, so the shift is never
 * out of range.  Returns 0 for invalid dimensions or an unknown format. */
PVRTC_API size_t pvrtc_mip_size(pvrtc_format fmt, unsigned width,
                                unsigned height, unsigned level);

/* ------------------------------------------------------------------ */
/* Encoder / decoder                                                   */
/* ------------------------------------------------------------------ */

/* Encode RGBA8 (linear, top-left origin) into PVRTC data.  `out` must hold
 * pvrtc_encoded_size(fmt, width, height) bytes; it needs no alignment.
 *
 * PVRTC1 (generation 1) requires power-of-two dimensions, exactly as
 * PVRTexTool does.  PVRTC2 accepts any dimensions; rows and columns that are
 * not a multiple of the word size are encoded against clamped edge texels.
 *
 * Flags are a bitwise OR of the PVRTC_ENCODE_* values; 0 selects the
 * default (fast) mode.
 *
 * Returns 0 on success, 1 for invalid arguments (NULL pointers, unknown
 * format, unsupported dimensions) and 2 if the encoder's internal working
 * memory cannot be allocated.
 *
 * Encoding the same image twice with the same arguments produces identical
 * output.  Different encoders may produce different (equally valid)
 * bitstreams for the same image; see README.md. */
PVRTC_API int pvrtc_encode(pvrtc_format fmt, const uint8_t *rgba,
                           unsigned width, unsigned height, uint8_t *out,
                           unsigned flags);

/* Decode PVRTC data into RGBA8 (linear).  `rgba` must hold
 * width*height*4 bytes.  `data` must hold
 * pvrtc_encoded_size(fmt, width, height) bytes (it is read, never written).
 *
 * Formats without alpha decode with alpha 255.
 *
 * Returns 0 on success, 1 for invalid arguments (NULL pointers, unknown
 * format, unsupported dimensions) or if internal memory cannot be
 * allocated. */
PVRTC_API int pvrtc_decode(pvrtc_format fmt, const uint8_t *data,
                           unsigned width, unsigned height, uint8_t *rgba);

/* As pvrtc_decode() but with explicit decoder options. */
PVRTC_API int pvrtc_decode_ex(pvrtc_format fmt, const uint8_t *data,
                              unsigned width, unsigned height, uint8_t *rgba,
                              unsigned flags);

/* ------------------------------------------------------------------ */
/* Mipmap helper                                                       */
/* ------------------------------------------------------------------ */

/* Area-weighted (box filtered) downsample of an RGBA8 image to any
 * dimensions, for building mip chains.  `dst` holds dw*dh*4 bytes.  Source
 * and destination may be the same buffer only when the dimensions are equal;
 * otherwise they must not overlap.
 *
 * Returns 0 on success and 1 for NULL pointers or zero dimensions (dw and
 * dh must also be within PVRTC_MAX_DIMENSION). */
PVRTC_API int pvrtc_downsample(const uint8_t *src, unsigned sw, unsigned sh,
                               uint8_t *dst, unsigned dw, unsigned dh);

/* ------------------------------------------------------------------ */
/* Transfer functions                                                  */
/* ------------------------------------------------------------------ */

/* sRGB <-> linear helpers (8-bit), for callers that want a gamma-correct
 * pipeline.  PVRTC data itself always stores linear values.  These use the
 * standard closed forms and match PVRTexTool's own conversion.  An 8-bit
 * sRGB -> linear -> sRGB round trip is not exactly lossless: the linear
 * table is not injective at the dark end, and values come back within 6
 * units of where they started. */
PVRTC_API uint8_t pvrtc_srgb_to_linear8(uint8_t v);
PVRTC_API uint8_t pvrtc_linear_to_srgb8(uint8_t v);

/* ------------------------------------------------------------------ */
/* PVR container (.pvr v3)                                             */
/* ------------------------------------------------------------------ */

/* A parsed container.  `data` points into the buffer passed to
 * pvrtc_pvr_read() and must not outlive it; this struct never owns
 * memory. */
typedef struct pvrtc_pvr {
    unsigned width;
    unsigned height;
    unsigned format;      /* pvrtc_format value */
    unsigned colour_space;/* as recorded in the file (informational) */
    unsigned mip_count;   /* >= 1 */
    unsigned face_count;  /* 1 or 6 */
    const uint8_t *data;  /* face major, then mip level */
    size_t data_size;     /* total bytes of `data` */
} pvrtc_pvr;

/* Total size of a texture's compressed payload including all mip levels and
 * faces, in the order pvrtc_pvr_write() writes it.  Returns 0 for an
 * invalid format, dimensions or counts (mip_count 1..32, face_count 1 or 6).
 */
PVRTC_API size_t pvrtc_pvr_payload_size(unsigned format, unsigned width,
                                        unsigned height, unsigned mip_count,
                                        unsigned face_count);

/* Write a .pvr v3 file.  `tex->data` must hold
 * pvrtc_pvr_payload_size() bytes (a NULL `data` is allowed only when `out`
 * is NULL, for a size query).
 *
 * Returns the file size in bytes when `out` is NULL, or the number of bytes
 * written.  Returns 0 for invalid arguments, when `cap` is too small, or
 * when `tex->data_size` is smaller than the payload.
 *
 * The colour-space field is always written as 0 because PVRTC payloads
 * store linear values. */
PVRTC_API size_t pvrtc_pvr_write(const pvrtc_pvr *tex, uint8_t *out,
                                 size_t cap);

/* Read a .pvr v3 file.  `tex->data` points into `buf`, which must outlive
 * `tex`.  The file is treated as untrusted input: counts, dimensions,
 * depth, surfaces, faces and pixel format are all validated, and the
 * payload must fit inside `size`.
 *
 * Returns 0 on success, 1 for a malformed or truncated file, 2 when the
 * container is not PVR v3, and 3 when the pixel format is not one of the
 * six PVRTC formats this library implements. */
PVRTC_API int pvrtc_pvr_read(const uint8_t *buf, size_t size, pvrtc_pvr *tex);

/* Offset of mip level `level` inside a payload written by this library
 * (face-major, mip-minor; the offset within one face).  `level` is clamped
 * to mip_count-1.  Returns 0 for invalid arguments. */
PVRTC_API size_t pvrtc_pvr_mip_offset(unsigned format, unsigned width,
                                      unsigned height, unsigned mip_count,
                                      unsigned level);

#ifdef __cplusplus
}
#endif

#endif /* RCOMPRESS_PVRTC_H */
