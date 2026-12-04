# Security policy

## Supported versions

Security fixes are made on the latest 1.x release and on `main`.

| Version | Supported |
|---------|-----------|
| 1.0.x   | yes |
| < 1.0   | no  |

## Reporting a vulnerability

Please do not open a public issue for a security problem. Report it privately
through the repository's **Security** tab ("Report a vulnerability", GitHub
private security advisories). If that is unavailable, contact the maintainer
listed on the repository profile.

Include the version or commit, the platform and compiler, a description of the
problem, and a minimal input that triggers it. If you can, include an
AddressSanitizer/UndefinedBehaviorSanitizer report.

You can expect an acknowledgement, an assessment of severity, and a fix or a
public explanation. Please allow time for a release before disclosing.

## Scope

RCompress parses untrusted `.pvr` files and compresses untrusted images. In
scope:

* Out-of-bounds reads or writes, integer overflow or underflow in
  `pvrtc_pvr_read`, `pvrtc_decode*`, `pvrtc_encode` or the size helpers.
* Crashes or excessive allocation caused by malformed headers (bad counts,
  dimensions, depth, surfaces, faces, pixel formats, truncated payloads).
* Memory leaks or use-after-free in the library or CLI.
* Command injection or file overwrite through CLI arguments.

The reader bounds every count before use and rejects payloads that do not fit
the buffer; reports that defeat those checks are especially valuable.

Out of scope:

* Bitstreams that are valid but unusual and decode correctly.
* Quality differences between encoders (see `README.md`).
* Behaviour of PVRTexTool or GPU drivers, which are not part of this project.
* Legal questions about patents or trademarks. This project makes no legal
  conclusions; raise those with a human reviewer rather than as a security
  report.

## Known limits

The library has no network, file or process access. Only the CLI reads files,
and only the paths you pass it. The CLI is not a sandbox: run it on inputs you
are willing to parse.
