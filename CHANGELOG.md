# Changelog

All notable changes to RCompress are documented here. The project follows
semantic versioning for the public library API and the CLI.

## 1.0.0 - 2026-12-04

Initial public release.

### Codec

* PVRTC1 and PVRTC2, 2 and 4 bpp, RGB and RGBA: encoder and decoder.
* PVRTC1 decoder is bit-exact against PVRTexTool 4bpp output; PVRTC2 follows
  the standard modulation path, with the hard-transition modes available
  through `pvrtc_decode_ex(..., PVRTC_DECODE_HARD_TRANSITIONS)`.
* Linear-light codec with sRGB helpers matching PVRTexTool's conversions.

### Library API

* `include/pvrtc.h` documents every function: ownership, allocation, buffer
  sizes, alignment, error codes, thread safety and limits.
* Added `PVRTC_API` export macro and `PVRTC_VERSION_*` macros, including
  `PVRTC_VERSION_STRING`.
* Added `PVRTC_MAX_DIMENSION` and documented the 2x2 word minimum.
* `pvrtc_encoded_size` and `pvrtc_mip_size` now reject unknown formats
  instead of treating them as 4bpp.
* `pvrtc_pvr_payload_size` now rejects face counts other than 1 or 6, which
  is what the reader and writer already enforced.
* `pvrtc_pvr_write` now rejects a NULL payload when writing (previously it
  returned success and left uninitialised bytes in the output). A NULL payload
  with a NULL output buffer is still the size query.

### CLI

* Added `--version` and per-command `--help`.
* `--mips` accepts `full` or a level count from 1 to 32; invalid values are
  a usage error (previously `--mips 0` silently meant "full chain" and
  non-numeric values were accepted as garbage).
* `--level` validates its value and reports a missing value (previously a
  trailing `--level` was silently ignored).
* Unknown options and commands print a hint and exit with status 2.
* Documented exit status: 0 success, 1 codec or file error, 2 usage error.

### Build

* CMake project renamed RCompress; the library target remains `pvrtc`.
* Options `BUILD_SHARED_LIBS`, `PVRTC_BUILD_CLI`, `PVRTC_BUILD_TESTS` and
  `PVRTC_SANITIZE`.
* Install rules for the header, library, CLI and docs, plus an exported
  `pvrtc::pvrtc` CMake package for `find_package(pvrtc CONFIG REQUIRED)`.
* `build.sh` documented as the CMake-free path and kept working.

### Verification

* Unit coverage for non-square, tiny and arbitrary dimensions, mip chains,
  6-face containers, the downsample helper, argument validation and the
  PVRTC2 hard-transition flag.
* An end-to-end CLI smoke test covering encode, decode, info, selftest, exit
  statuses and malformed files; CTest runs all three suites.
* Both suites belong to the maintainer's development harness and are not
  shipped with this repository. `pvrtc selftest` is included and exercises
  encode and decode in all six formats.

### Documentation and licensing

* Rewritten README: build instructions for Windows and Linux, CLI and API
  usage, measured results, known limitations and contribution rules.
* Added `CONTRIBUTING.md`, `SECURITY.md`, `THIRD_PARTY_NOTICES.md`, issue
  and pull request templates, and a GitHub Actions CI workflow.

Quality and conformance numbers from the existing measurements are
unchanged; see `README.md`. The codec's bitstream behaviour is unchanged
except for the validation fixes above, which only affect invalid arguments.
