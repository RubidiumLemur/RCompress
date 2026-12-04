# PVRTC and the PVR container, as implemented by RCompress

This document records what RCompress implements: the six PVRTC formats and
the PVR v3 container. `README.md` covers the public API, building, the CLI and
the measured results; this file is the bit-level reference.

Every statement below is either taken from the public Khronos Data Format
Specification, chapter 24 (PVRTC), or was confirmed by black-box experiments
against an installed PVRTexTool. No binary of PVRTexLib or PVRTexTool was
decompiled, disassembled or copied.

## 1. The compressed formats

| Enum | PVR v3 value | PVRTexTool name | Bits/pixel | Word size |
|------|--------------|-----------------|-----------|-----------|
| 0 | `PVRTC_FORMAT_1_2BPP_RGB`  | `PVRTCI_2BPP_RGB`  | 2 | 8x4 texels |
| 1 | `PVRTC_FORMAT_1_2BPP_RGBA` | `PVRTCI_2BPP_RGBA` | 2 | 8x4 texels |
| 2 | `PVRTC_FORMAT_1_4BPP_RGB`  | `PVRTCI_4BPP_RGB`  | 4 | 4x4 texels |
| 3 | `PVRTC_FORMAT_1_4BPP_RGBA` | `PVRTCI_4BPP_RGBA` | 4 | 4x4 texels |
| 4 | `PVRTC_FORMAT_2_2BPP`      | `PVRTCII_2BPP`     | 2 | 8x4 texels |
| 5 | `PVRTC_FORMAT_2_4BPP`      | `PVRTCII_4BPP`     | 4 | 4x4 texels |

Each word is 64 bits. The low 32 bits are the modulation word, the high 32
bits are the colour word.

## 2. Colour word

The colour word holds two endpoints, A (bits 46..33, i.e. bits 14..1 of the
colour word) and B (bits 62..48, i.e. bits 30..16).

PVRTC1 has an opacity flag for each endpoint; PVRTC2 has a single opacity bit
for the word.

```
PVRTC1, A opaque     (bit 15 = 1): R5 G5 B4      (R bits 14..10, G 9..5, B 4..1)
PVRTC1, A translucent(bit 15 = 0): A3 R4 G4 B3   (A 14..12, R 11..8, G 7..4, B 3..1)
PVRTC1, B opaque     (bit 31 = 1): R5 G5 B5      (R 30..26, G 25..21, B 20..16)
PVRTC1, B translucent(bit 31 = 0): A3 R4 G4 B4   (A 30..28, R 27..24, G 23..20, B 19..16)

PVRTC2, opaque       (bit 31 = 1): A = R5 G5 B4, B = R5 G5 B5
PVRTC2, translucent (bit 31 = 0): A = A3 R4 G4 B3, B = A3 R4 G4 B4
PVRTC2 bit 15 = H (hard transition flag), 0 for standard modulation.
```

4-bit channels are expanded to 5 bits by bit replication (`(c<<1)|(c>>3)`),
3-bit channels by `(c<<2)|(c>>1)`. PVRTC2 pads colour B's stored 3-bit alpha
with a one, so its translucent alpha levels are the odd 4-bit values.

## 3. Modulation word

### 4 bpp
Two bits per texel, `2 * (4 * y + x)` with `x` in 0..3 and `y` in 0..3.

* `M = 0` (bit 32): weights `{0, 3, 5, 8}/8`.
* `M = 1`: weights `{0, 4, 4, 8}/8`; code `0b10` is punch-through.

Punch-through decodes to transparent black in PVRTexTool's PVRTC2 path; for
PVRTC1 it keeps the 50:50 RGB blend and clears alpha (this matches the
reference decoder bit for bit on PVRTC1 files).

### 2 bpp
* `M = 0`: one bit per texel, `8 * y + x`; 0 selects image A, 1 selects B.
* `M = 1`: a 2-bit code per *even* texel in a checkerboard; odd texels
  average their neighbours (mode bits 0 and 20 of the modulation word select
  full/vertical-only/horizontal-only averaging).

## 4. Reconstruction

For every texel the four surrounding words contribute with bilinear weights
derived from the texel's position inside the word. The interpolation weights
are integers summing to 16 (4bpp) or 64 (2bpp), and the final conversion to
8 bits is:

```
5.4 fixed point, RGB:   out = (c >> 1) + (c >> 6)
4.4 fixed point, alpha: out = c + (c >> 4)
2bpp RGB uses          (c >> 2) + (c >> 7)
2bpp alpha uses        (c >> 1) + (c >> 5)
```

The result is `A_interp * (8 - w)/8 + B * w/8`.

## 5. Word addressing

* PVRTC1: words are stored in reflected Morton order over the word grid, and
  texture coordinates wrap toroidally. Dimensions must be powers of two (this
  is enforced by PVRTexTool as well) and the grid is at least 2x2 words.
* PVRTC2: words are stored in raster order and coordinates clamp at the edges.

## 6. PVR v3 container

Little endian, 52-byte header followed by an optional metadata block and the
payload.

```
 0   'P' 'V' 'R' 0x03
 4   flags                  (u32)
 8   pixel format           (u64, low 32 bits hold the enum above)
16   colour space           (u32, 0 = linear)
20   channel type           (u32, 0 = UNorm)
24   height                 (u32)
28   width                  (u32)
32   depth                  (u32, 1)
36   surface count          (u32, 1)
40   face count             (u32, 1 or 6)
44   mip count              (u32)
48   metadata size in bytes (u32)
52   metadata, then faces (outer) and mip levels (inner)
```

PVRTexTool writes a 16-byte metadata block (`'P' 'V' 'R' 3`, 6, 4, 0) and
this library reproduces it. The colour-space field is written as 0, like
PVRTexTool does. Measured behaviour: with 1 in that field, decoding one of
our files with PVRTexTool's `-d` came out about 10 dB away from the source
(the payload is linear, but the tool appears to skip its linear-to-sRGB
conversion); with 0 the output matches, so the field is forced to 0.

## 7. Observed PVRTexTool behaviour worth knowing

* Input images are treated as sRGB and converted to linear before
  compression; `-d` output is sRGB encoded. PVRTC itself always stores
  linear values.
* Power-of-two dimensions are required for PVRTC1 (`Error: Texture dimensions
  must be a power of two`).
* For RGB formats the alpha channel of the source is ignored and decodes as
  255.
* The software decompressor ignores the PVRTC2 hard-transition flag `H`; this
  library matches that by default and exposes the hard-transition modes
  through `pvrtc_decode_ex(..., PVRTC_DECODE_HARD_TRANSITIONS)`.

## 8. How the bit layout was established

Differential probing: single-bit modifications of a reference `.pvr` were
decoded by PVRTexToolCLI and compared against the unmodified decode. Changing
one bit at a time in each of the 64 bits identified the field boundaries,
the opacity flags and the modulation layout; the weight tables were recovered
by synthesising words with known endpoints and reading back the decoded
colours. The scripts used for this are kept with the development harness,
which is not part of this repository.

## 9. What is tested

The behaviour described here is pinned by the development test harness, which
is not part of this repository: the size and mip helpers, minimum 2x2 word
grids, 2bpp and 4bpp round trips in both generations, RGB and RGBA, non-square
and arbitrary PVRTC2 dimensions, mip chains, 6-face payloads, the container
reader's rejection of malformed headers and truncated payloads, the downsample
helper, the sRGB round-trip bound, PVRTC2's non-interpolated mode and the fact
that the encoder leaves the hard-transition flag clear. The shipped
`pvrtc selftest` exercises encode and decode in all six formats, and the
harness passes under AddressSanitizer and UndefinedBehaviorSanitizer.
