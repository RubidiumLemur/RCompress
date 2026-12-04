---
name: Bug report
about: Something builds wrong, crashes, or produces an incorrect result
title: ""
labels: bug
assignees: ""
---

## What happened

A clear description of the problem, including the exact command or code that
triggers it.

## Expected result

What you expected instead.

## Steps to reproduce

1.
2.
3.

Include a minimal input (image or `.pvr`) if you can, or the exact
dimensions and pixel format so it can be generated.

## Version and environment

* RCompress version or commit:
* Build: CMake / `build.sh`, static / shared
* Platform and compiler (for example Windows 11 MSVC 19.4, Ubuntu 24.04 GCC 13):
* CMake version, if used:

## Format and size

* Format(s) involved (`pvrtc1-2-rgb`, `pvrtc2-4`, ...):
* Dimensions and mip levels:
* RGB or RGBA source:

## Logs

Paste the failing output, including the exit status. If it is a crash,
include an AddressSanitizer or UndefinedBehaviorSanitizer report when you have
one.

```
(output here)
```

## Checklist

- [ ] I searched the existing issues.
- [ ] I can reproduce this on the latest `main`.
- [ ] This is not a security report (those go through `SECURITY.md`).
