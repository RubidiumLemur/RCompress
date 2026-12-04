# Third-party notices

RCompress is MIT licensed; see `LICENSE`. This file lists the third-party
code and data the repository contains or depends on, and what it does not
contain.

## Vendored source

### stb_image.h (v2.34) and stb_image_write.h (v1.19)

* Author: Sean Barrett and contributors, <https://github.com/nothings/stb>
* Location: `third_party/stb_image.h`, `third_party/stb_image_write.h`
* Use: PNG/JPEG/BMP/TGA input and PNG output in the command line tool only.
  The library itself never includes them.
* Licence: dual-licensed. The author offers **Alternative A (MIT)** and
  **Alternative B (public domain)**; the full text of both is at the end of
  each file. This project relies on the MIT alternative, which is compatible
  with the project's own MIT licence; redistribution and modification are
  allowed with the copyright and permission notice retained. The files are
  unmodified.
* `README.md` and `docs/FORMAT.md` refer to them as "public domain / MIT".

No other third-party source is vendored. There are no submodules, no
downloaded dependencies and no generated binaries.

## Reference material, not included

The **Khronos Data Format Specification**, chapter 24 ("PVRTC Compressed
Texture Image Formats"), is the public specification this implementation was
written from. It is documentation, not code, and is not included here.

**PVRTexTool** and **PVRTexLib** (Imagination Technologies) are proprietary
and are **not** part of this repository. They are not linked against, not
vendored, and not required to build or use RCompress. The author's
development scripts, kept outside this repository, can use an installed
PVRTexToolCLI as a black-box measurement oracle; that is a local tool the user
installs separately, and no part of it is redistributed here. No PVRTexTool code, tables or data were copied.

## Test assets

The test fixtures and the benchmark and validation images referenced in
`README.md` are generated synthetically by the development harness. They
contain no third-party content and are not part of this repository.

## Trademarks

PVRTC, PowerVR, PVRTexTool and Imagination are names or trademarks of
Imagination Technologies. This project uses the PVRTC/PVRTC2 format names
descriptively and is not affiliated with or endorsed by Imagination
Technologies. This notice makes no legal conclusion about trademark or patent
status.

## Build and test dependencies

* A C99 compiler: MSVC, GCC or Clang.
* CMake 3.16 or newer (canonical build).
* libm on non-Windows platforms (part of the C library environment).
* Optional: clang plus `llvm-ar`/`ar` for `build.sh`.

None of these are redistributed.
