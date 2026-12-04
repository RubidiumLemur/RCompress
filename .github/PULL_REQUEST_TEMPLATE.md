## Summary

What changed, and why. Link the issue if there is one.

## Type of change

- [ ] Bug fix
- [ ] New feature
- [ ] Build or packaging
- [ ] Documentation
- [ ] Tests only

## Testing

Describe what you ran, with the exact commands and the result. At minimum:

```sh
cmake -S . -B build
cmake --build build --config Release
./build/pvrtc selftest        # build/Release/pvrtc.exe on Windows
```

- [ ] Build is warning-free (`/W4` on MSVC, `-Wall -Wextra -Wpedantic` on GCC/Clang)
- [ ] `pvrtc selftest` passes
- [ ] Sanitizer build passes, if the change touches memory handling
- [ ] New or changed behaviour is covered where the test harness is available, or reproduced above
- [ ] `CHANGELOG.md` updated for user-visible changes

## Compatibility

- [ ] No public API change
- [ ] Public API changed and documented (explain below)
- [ ] Bitstream output changed (explain why and what it affects)
- [ ] Quality or performance changed (include before/after numbers)

## Clean-room checklist

- [ ] No code, tables or data copied from PVRTexLib, PVRTexTool or another
      proprietary implementation
- [ ] No proprietary binary was decompiled or disassembled
- [ ] Any new file has a licence header or is listed in `THIRD_PARTY_NOTICES.md`

## Notes for reviewers

Anything else worth knowing.
