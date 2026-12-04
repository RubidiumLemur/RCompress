# Contributing to RCompress

Thanks for taking a look. RCompress is a small C99 codec; the most useful
contributions are bug reports with a reproduction, test images that expose a
real problem, and focused patches.

## Before you start

* RCompress is an independent implementation. **Do not submit code copied
  from PVRTexLib, PVRTexTool, or any other proprietary implementation**,
  and do not decompile or disassemble those binaries. Using an installed
  PVRTexTool as a black-box oracle (encode/decode a known image, compare the
  result) is fine and is how the existing measurements were made.
* Keep the public API stable. If a change genuinely needs an API change,
  document it in `CHANGELOG.md` and explain why in the pull request.
* Do not reduce format support, weaken argument validation, or replace the
  encoder/decoder with another implementation.

## Build and test

```sh
cmake -S . -B build
cmake --build build --config Release
./build/pvrtc selftest
```

`--config` is only needed for Visual Studio generators, where the binary
lands in `build/Release/`. The same commands work on Linux with GCC or Clang.

The unit and CLI test suites (`codec`, `selftest`, `cli`) belong to the
maintainer's development harness and are not published in this repository; a
plain clone configures with `PVRTC_BUILD_TESTS=OFF`. If you have the harness,
`ctest --test-dir build -C Release --output-on-failure` still runs it.

Without CMake:

```sh
sh build.sh build
```

Sanitizers (GCC/Clang):

```sh
cmake -S . -B build-san -DPVRTC_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-san
./build-san/pvrtc selftest
```

On MSVC, `-DPVRTC_SANITIZE=ON` adds `/fsanitize=address`.

## What a change should include

* A regression test where the development harness is available, or a minimal
  reproduction plus the `pvrtc selftest` output in the pull request. A bug fix
  should show the failure before the fix.
* A clean build with no new warnings under `/W4` (MSVC) or
  `-Wall -Wextra -Wpedantic` (GCC/Clang).
* Documentation updates when behaviour, limits or usage change
  (`README.md`, `include/pvrtc.h`, `docs/FORMAT.md`, `CHANGELOG.md`).
* No unrelated changes: keep patches focused, and keep the existing file
  layout.

## Style

* C99, no compiler extensions (`CMAKE_C_EXTENSIONS OFF`).
* Four-space indentation, no tabs, 80 columns where practical.
* Declare variables at the top of a block, as the existing code does.
* Prefer explicit bounds checks over relying on callers. The container
  reader treats its input as untrusted.
* Comments explain *why*, especially where the specification is ambiguous
  or a choice deliberately differs from PVRTexTool.

## Reporting bugs

Use the issue template. Include the commit or version, platform and
compiler, the exact command or code, the expected and actual result, and the
format and dimensions involved. A minimal input image or `.pvr` file (or a
description that lets us generate one) makes the report much more useful.

Security issues should follow `SECURITY.md` instead of the public issue
tracker.

## Pull requests

Use the pull request template. Describe what changed and why, how you tested
it, and any API, quality or format implications. By submitting a pull request
you agree that your contribution is licensed under the project's MIT licence.
