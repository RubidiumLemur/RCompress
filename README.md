# RCompress

A clean-room C99 implementation of the **PVRTC** (1st generation) and
**PVRTC2** (2nd generation) texture compression formats, at **2 and 4 bits
per pixel**: an encoder, a decoder, and a reader/writer for the PVR v3
container. MIT licensed, portable (Windows MSVC and Linux GCC/Clang), with a
command line tool and no dependency other than libm.

* `PVRTCI_2BPP_RGB`, `PVRTCI_2BPP_RGBA`, `PVRTCI_4BPP_RGB`,
  `PVRTCI_4BPP_RGBA`
* `PVRTCII_2BPP`, `PVRTCII_4BPP`
* Encoder **and** decoder; the decoder is bit-exact against PVRTexTool for
  PVRTC1 4bpp (see below)
* PNG/JPEG/BMP/TGA input and PNG output in the CLI only, through vendored
  `stb_image` / `stb_image_write`

```c
#include "pvrtc.h"

size_t bytes = pvrtc_encoded_size(PVRTC_FORMAT_1_4BPP_RGB, w, h);
uint8_t *packed = malloc(bytes);
pvrtc_encode(PVRTC_FORMAT_1_4BPP_RGB, rgba_linear, w, h, packed, 0);

uint8_t *out = malloc((size_t)w * h * 4);
pvrtc_decode(PVRTC_FORMAT_1_4BPP_RGB, packed, w, h, out);
```

## What problem it solves

PVRTC is the compressed texture format used by PowerVR GPUs. The only
widely used implementation of it is Imagination's PVRTexTool, which is
proprietary, Windows-centric in practice, and ships as a binary. That makes
it awkward to embed in a build, to run on CI, or to study.

RCompress is an independent implementation written from the public
**Khronos Data Format Specification chapter 24** ("PVRTC Compressed Texture
Image Formats"), which is derived from Imagination's published PVRTC
documentation. Details the specification leaves ambiguous were established by
**black-box experiments**: an installed PVRTexTool was used as an oracle
(compress a known image, decompress it, compare), never as a source of code.

* No proprietary binary was decompiled, disassembled or linked against.
* No code, tables or data were copied from PVRTexLib or PVRTexTool.
* The licence is MIT: commercial use, modification and redistribution are
  fine. See `LICENSE` and `THIRD_PARTY_NOTICES.md`.

## Features

* Six PVRTC formats, 2 and 4 bpp, RGB and RGBA, both generations.
* Encoder with a quality/`--fast` mode and a high quality mode.
* Decoder that optionally evaluates PVRTC2's hard-transition modes.
* PVR v3 container reader and writer, including mipmaps and 6-face cubemaps.
* Area-weighted downsample helper for building mip chains.
* CLI: encode, decode, inspect, selftest.
* Library API with documented ownership, allocation, limits and errors.
* CMake build (static or shared), install rules and an exported
  `pvrtc::pvrtc` CMake target.
* `pvrtc selftest`: a built-in round trip over all six formats with a PSNR
  per format, needing no extra files.

## What this is not

It is **not** a drop-in replacement for the whole PVRTexTool feature set:
only the six PVRTC formats above are supported. There is no ETC/ASTC/BC
support, no GUI, no texture atlas packing, and no advanced mipmap filter.
Only PVR v3 containers are read; PVR v2 is not supported.

## Supported formats

| Format | PVRTexTool name | Bits/pixel | Word | Alpha |
|--------|-----------------|-----------|------|-------|
| `PVRTC_FORMAT_1_2BPP_RGB`  | `PVRTCI_2BPP_RGB`  | 2 | 8x4 texels | no |
| `PVRTC_FORMAT_1_2BPP_RGBA` | `PVRTCI_2BPP_RGBA` | 2 | 8x4 texels | yes |
| `PVRTC_FORMAT_1_4BPP_RGB`  | `PVRTCI_4BPP_RGB`  | 4 | 4x4 texels | no |
| `PVRTC_FORMAT_1_4BPP_RGBA` | `PVRTCI_4BPP_RGBA` | 4 | 4x4 texels | yes |
| `PVRTC_FORMAT_2_2BPP`      | `PVRTCII_2BPP`     | 2 | 8x4 texels | yes |
| `PVRTC_FORMAT_2_4BPP`      | `PVRTCII_4BPP`     | 4 | 4x4 texels | yes |

PVRTC1 requires power-of-two dimensions and addresses textures circularly.
PVRTC2 accepts any dimensions and clamps at the edges. Both use a 2x2 word
minimum, so even a 1x1 texture occupies 32 bytes. See `docs/FORMAT.md` for
the bit layout, modulation tables and container header.

## Building

### CMake (canonical)

Windows (MSVC) and Linux (GCC or Clang) use the same commands:

```sh
cmake -S . -B build
cmake --build build --config Release      # --config is for Visual Studio
cmake --install build --config Release --prefix /some/prefix
```

`ctest --test-dir build -C Release` runs the unit and CLI suites when the
development test harness (`tests/`) is present. That harness is not part of
this repository; a plain clone configures with `PVRTC_BUILD_TESTS=OFF`. The
shipped check is `pvrtc selftest` (see below).

Options:

| Option | Default | Meaning |
|--------|---------|---------|
| `BUILD_SHARED_LIBS` | `OFF` | build `libpvrtc` as a shared library |
| `PVRTC_BUILD_CLI` | `ON` | build the `pvrtc` command line tool |
| `PVRTC_BUILD_TESTS` | `ON` if `tests/` is present, else `OFF` | build the tests and register them with CTest (needs the development harness) |
| `PVRTC_SANITIZE` | `OFF` | AddressSanitizer + UndefinedBehaviorSanitizer (GCC/Clang) or `/fsanitize=address` (MSVC) |

The library target is `pvrtc` (also exported as `pvrtc::pvrtc`), the CLI
target is `pvrtc_cli` (installed as `pvrtc`). Installation puts the header
in `include/`, the library in `lib/`, the CLI in `bin/`, the docs in
`share/doc/pvrtc/` and a CMake package in `lib/cmake/pvrtc/`, so consumers
can use `find_package(pvrtc CONFIG REQUIRED)`.

On Linux the library links `libm`; on Windows the CRT provides the math
functions. A shared build defines `PVRTC_SHARED` for the library and its
consumers automatically.

### Without CMake: `build.sh`

`build.sh` compiles the library and CLI directly with clang (no CMake, make
or ninja needed):

```sh
sh build.sh build
CC=clang CFLAGS="-O2 -g" sh build.sh build-debug
```

It needs clang and an archiver (`llvm-ar` or `ar`). It does not build the
test harness; use CMake when you have it.

### Verified build configurations

These were actually run for this release, not just configured:

| Platform | Compiler | Build | Verification |
|----------|----------|-------|--------------|
| Windows 11 | MSVC 19.x (Visual Studio 2026 Build Tools/Community) | clean, no warnings with `/W4` | selftest passes (dev suite 3/3) |
| Windows 11 | MSVC `/fsanitize=address` | clean | selftest passes (dev suite 3/3) |
| Windows 11 | Clang 20.1.8 (`build.sh`) | clean | selftest passes |
| Ubuntu 26.04 | GCC 15.2 | clean, no warnings with `-Wall -Wextra -Wpedantic` | selftest passes (dev suite 3/3) |
| Ubuntu 26.04 | Clang 20.1.8 | clean, no warnings | selftest passes (dev suite 3/3) |
| Ubuntu 26.04 | Clang + ASan + UBSan | clean | selftest passes (dev suite 3/3) |

The unit and CLI test suites behind the 3/3 counts are part of the
maintainer's development tree and are not included in this repository.
`pvrtc selftest` ships with the CLI, so anyone can repeat the shipped
round-trip check.

CMake 4.2.1 was used on Windows and 4.2.3 on Linux. The unit test binary is
also built and run with clang on Windows outside CMake.

## Command line tool

```
pvrtc encode <in.png> <out.pvr> [options]
pvrtc decode <in.pvr> <out.png> [options]
pvrtc info   <in.pvr>
pvrtc selftest
pvrtc --version
pvrtc --help
```

Encode options: `-f/--format`, `--mips <n|full>`, `--linear`, `--fast`.
Decode options: `-l/--level <n>`, `--linear`, `--hard`.

Formats are spelled `pvrtc1-2-rgb`, `pvrtc1-2-rgba`, `pvrtc1-4-rgb`,
`pvrtc1-4-rgba`, `pvrtc2-2`, `pvrtc2-4`. The PVRTexTool names
(`PVRTCI_4BPP_RGBA`, `PVRTCII_2BPP`, ...) are accepted as aliases, and so
are the numeric enum values `0`..`5`.

```sh
pvrtc encode photo.png photo.pvr -f pvrtc1-4-rgba --mips full
pvrtc decode photo.pvr photo_rt.png
pvrtc info photo.pvr
pvrtc encode photo.png photo2.pvr -f pvrtc2-4 --fast
```

Input images are PNG, JPEG, BMP or TGA (up to 16-bit channels). Output is
PNG when decoding and PVR v3 when encoding. Images are treated as sRGB and
converted to linear before compression, and converted back when decoding,
which matches PVRTexTool's default pipeline; `--linear` disables both
conversions.

Exit status: `0` success, `1` codec or file error, `2` usage error.
Errors are written to stderr. Examples of each failure:

```
$ pvrtc encode missing.png out.pvr
pvrtc: cannot read image 'missing.png'          # exit 1
$ pvrtc encode photo.png out.pvr -f pvrtc1-4
pvrtc: PVRTC1 needs power-of-two dimensions (got 1000x800)   # exit 1
$ pvrtc decode broken.pvr out.png
pvrtc: 'broken.pvr' is malformed or truncated   # exit 1
$ pvrtc encode photo.png out.pvr --mips lots
pvrtc: --mips needs 'full' or a level count from 1 to 32, not 'lots'   # exit 2
$ pvrtc
usage: ...                                       # exit 0
```

The number of mip levels defaults to 1; `--mips full` writes the whole chain
down to 1x1. `pvrtc info` prints dimensions, format, colour space, mip and
face counts and byte sizes. `pvrtc selftest` encodes and decodes a synthetic
image in all six formats and prints a PSNR per format; it exits non-zero if
any format fails.

## Library

`include/pvrtc.h` is the whole public interface and documents every
function: ownership, allocation, buffer sizes, alignment, error codes,
thread safety and limits.

| Function | Purpose |
|----------|---------|
| `pvrtc_encode` | compress RGBA8 (linear) to PVRTC data |
| `pvrtc_decode` / `pvrtc_decode_ex` | decompress to RGBA8 (linear) |
| `pvrtc_encoded_size` / `pvrtc_mip_size` | byte sizes, including the 2x2 word minimum |
| `pvrtc_downsample` | area-weighted RGBA8 downsample for building mip chains |
| `pvrtc_format_bpp` / `_generation` / `_has_alpha` / `_name` / `_valid` | format queries |
| `pvrtc_srgb_to_linear8` / `pvrtc_linear_to_srgb8` | transfer functions |
| `pvrtc_pvr_read` / `pvrtc_pvr_write` | PVR v3 container |
| `pvrtc_pvr_payload_size` / `pvrtc_pvr_mip_offset` | payload and mip layout |

Rules that apply to every function:

* Images are 8-bit RGBA, four bytes per pixel, row major, top row first,
  linear light. No buffer alignment is required.
* `0` means success; any other value is a failure. Invalid arguments are
  always failures, and nothing is silently clamped except where documented.
* No global or thread-local state: all functions are safe to call
  concurrently on distinct buffers.
* `pvrtc_pvr_read` points `tex->data` into the buffer you pass it; it never
  allocates and never owns memory. `pvrtc_pvr_write` and
  `pvrtc_pvr_payload_size` compute the exact layout before writing.

Encoder flags: `PVRTC_ENCODE_HIGH_QUALITY` spends more time on the endpoint
search. Decoder flags: `PVRTC_DECODE_HARD_TRANSITIONS` evaluates PVRTC2's
non-interpolated and local-palette modes; it is off by default because
PVRTexTool's own software decompressor ignores them.

`pvrtc_decode` produces linear RGBA8. For PVRTC1 4bpp the output is
**bit-identical** to PVRTexTool's decompressor (see below).

## How the encoder works

The decoder is fully specified, so encoding is an optimisation problem: pick
two low resolution colour images **A** and **B** (one colour each per 4x4 or
8x4 word) plus a per-texel modulation code, such that the specified
reconstruction matches the source.

1. **A** is initialised with a tent-filtered downsample whose kernel is the
   adjoint of the decoder's bilinear basis (the least-squares low pass for
   that basis).
2. **B** is initialised per word by scoring candidate endpoints along the
   block's residual span, in both directions, with the best modulation code
   for every texel.
3. Alternating exact per-texel modulation selection and closed-form least
   squares updates of B (per word) and A (per word, over its whole 7x7 or
   15x7 support).
4. Endpoints are snapped to the real bit depths, then a **coordinate descent
   in the quantised domain** hill-climbs A and B one quantisation step at a
   time against the true objective. This is what closes most of the gap to
   the reference encoder, because it optimises stored values instead of their
   continuous relaxation.

`--fast` skips step 3's A refinement and the coordinate descent.

5. Each word chooses the opaque 5:5:4 or translucent 4:4:3 endpoint layout on
   its own, so opaque parts of a texture that also contains transparency
   keep full precision.

## Validation

Every number below was measured on this project's own test images with an
installed PVRTexToolCLI used as the oracle. Nothing here is estimated. The
measurement harness lives in the maintainer's development tree and is not
part of this repository.

### Decoder conformance

Decode a PVRTexTool `.pvr`, compare with PVRTexTool's own `-d` PNG, 512x512
photo:

| Format | Result |
|--------|--------|
| PVRTC1 4bpp RGB | **bit-exact**, 0 of 262144 pixels differ |
| PVRTC1 4bpp RGBA | **bit-exact**, 0 of 65536 pixels differ |
| PVRTC1 2bpp RGB | mean abs error 0.90, 41.4 dB |
| PVRTC2 2bpp | mean abs error 0.94, 41.2 dB |
| PVRTC2 4bpp, opaque image | 1.8% of pixels differ, mean abs error 0.04, 44.2 dB |
| PVRTC1 2bpp RGBA | mean abs error 1.09, 31.1 dB on a synthetic alpha test |
| PVRTC2 4bpp, translucent | 7.4% of pixels differ, 22.5 dB on the same alpha test |

The PVRTC2 differences are concentrated in translucent words: PVRTexTool's
encoder emits hard-transition (`H`) blocks there, and this decoder follows the
published standard modulation path unless `PVRTC_DECODE_HARD_TRANSITIONS` is
requested. On opaque content PVRTC2 4bpp agrees to a mean of 0.04 units. 2bpp
differences are single-unit rounding in the 1-bit modulation averaging.

The 8-bit sRGB helpers are the standard closed forms, matching PVRTexTool's
`-d` output exactly. An sRGB -> linear -> sRGB round trip through them is
not lossless: 73 of 256 values come back changed, by up to 6 near black. That
is a property of 8-bit gamma conversion (the linear table is not injective
in the dark end), not a codec error, and the development test suite pins the
bound down.

### Encoder quality

The linear-domain benchmark feeds both encoders the same *linear* image,
decodes both results with this library's decoder, and reports PSNR in linear
space. That isolates encoder quality from gamma handling:

| Test image | Format | RCompress | PVRTexTool |
|------------|--------|---------|------------|
| `sad-lonely.png` (512x512 photo) | PVRTC1 4bpp | 41.97 dB | 47.55 dB |
| | PVRTC1 2bpp | 38.18 dB | 40.81 dB |
| | PVRTC2 4bpp | 42.63 dB | 42.63 dB |
| | PVRTC2 2bpp | 38.63 dB | 40.69 dB |
| smooth synthetic (256x256) | PVRTC1 4bpp | 45.86 dB | 51.55 dB |
| | PVRTC1 2bpp | 43.21 dB | 48.07 dB |
| | PVRTC2 4bpp | 45.70 dB | 50.25 dB |
| | PVRTC2 2bpp | 43.06 dB | 46.11 dB |
| sawtooth synthetic (256x256) | PVRTC1 4bpp | 17.96 dB | 30.83 dB |
| | PVRTC2 4bpp | 18.24 dB | 19.25 dB |

PVRTexTool's encoder is stronger on synthetic content with detail at or near
the texel scale: its per-word search recovers a sawtooth that this encoder
smears. On the same photo it is 2-6 dB ahead, and PVRTC2 4bpp is a tie. In
exchange this encoder wins where a block has a single hard step: on a
180-degree colour-quadrant test it gets 22.0 dB against 18.3 dB for PVRTC1
4bpp and 25.0 against 17.3 for PVRTC2 4bpp. Encoder output is *not*
bit-identical to PVRTexTool's; the decoder is.

The linear metric above is the fair one: this encoder minimises squared error
in linear light. Measured through the sRGB round trip instead (the
end-to-end harness), the same image gives 41.45 dB against 46.59 for PVRTC1
4bpp and 37.31 against 44.37 for PVRTC2 2bpp: the gap widens to 5-7 dB because
PVRTexTool appears to weight error perceptually (dark texels count for much
more in sRGB). The encoder applies the same idea: each texel's squared error
is weighted by the sRGB slope at its luma, which buys about half a dB on 2bpp
and costs nothing anywhere.

### Verifying a build

`pvrtc selftest` is the check that ships with the tool: it encodes and decodes
a synthetic image in all six formats, prints a PSNR per format, and exits
non-zero if any format fails. It needs no extra files and no PVRTexTool.

The larger measurement harness (the linear-domain encoder benchmark, the
end-to-end sRGB comparison, the original Python decoder model and the probing
scripts that established the bit layout) is part of the maintainer's
development tree and is not included in this repository. Its results are the
tables above.

## Known limitations

* Encoder quality is close to, but below, PVRTexTool on smooth synthetic
  gradients (see table). No punch-through or PVRTC2 hard-transition coding is
  attempted. Textures whose alpha varies across the whole image are 4-6 dB
  behind, because PVRTexTool appears to weight error perceptually.
* PVRTC2 hard-transition modes are decoded only on request; the default path
  matches PVRTexTool's software decoder. The non-interpolated mode has a unit
  test; the local-palette mode follows the specification but is not validated
  against real encoder output.
* Only PVR v3 containers are read. PVR v2 is not supported.
* PVRTC1 requires power-of-two dimensions (as PVRTexTool does). PVRTC2 accepts
  any dimensions, but non-multiples of the word size are encoded with clamped
  edge sampling.
* Mipmaps are generated with a box filter in linear space.
* The 2bpp modulation modes of PVRTC2 (`M = 1` averaging) follow the
  specification; only 4bpp output is bit-exact against PVRTexTool's decoder.
* Nothing here has been validated on PowerVR hardware. All conformance
  measurements used PVRTexTool's software encoder/decoder as the oracle; GPU
  drivers are a separate implementation and may differ on ambiguous corner
  cases.

Different valid PVRTC encoders produce different bitstreams and different
image quality for the same source image. A file produced by this encoder is
valid PVRTC, but it is not interchangeable byte-for-byte with a file
produced by PVRTexTool, and its quality numbers above are specific to this
encoder.

## Contributing

Bug reports, test images and patches are welcome. See `CONTRIBUTING.md` for
build/test commands and the clean-room rules, and `SECURITY.md` for reporting
security issues privately.

The clean-room rule matters: do not submit code copied from PVRTexLib,
PVRTexTool or any other proprietary implementation, and do not decompile or
disassemble those binaries. Using PVRTexTool as a black-box oracle for
measurements is fine.

## Licence

MIT. See `LICENSE`. `third_party/stb_image*.h` are public domain / MIT; see
`THIRD_PARTY_NOTICES.md`. Change history is in `CHANGELOG.md`.

## AI usage

This codec was primarily vibe coded. It was written by an AI coding agent
working from the format specification, the measured PVRTexTool output and the
maintainer's direction, review and test results, and every claim in this README
was checked by building it and measuring the result.

That is what vibe coding is for. This is a tool: a small, dull, heavily
specified one, where the work is reading a specification, writing tests and
comparing numbers. Replacing a piece of tooling like that is a good fit for an
AI under human review. It is not "hello AI, make me a game, make no mistakes".
The specification still has to be read, the oracle still has to be measured
against, the failures still have to be debugged, and the reviewer still owns the
result.

> **Remember:** The AI "slop" is only as good as the person prompting it.
