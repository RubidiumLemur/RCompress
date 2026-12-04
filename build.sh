#!/bin/sh
# Builds libpvrtc.a and the pvrtc CLI with clang directly.
# Used on machines without make/ninja; CMakeLists.txt is the canonical build.
set -eu

CC="${CC:-clang}"
CFLAGS="${CFLAGS:--O2}"
OUT="${1:-build}"
# libm is a separate library everywhere but Windows, where clang links the
# CRT's math instead.
case "$(uname -s)" in
MINGW*|MSYS*|CYGWIN*) LIBM="" ;;
*) LIBM="-lm" ;;
esac

mkdir -p "$OUT/obj"

# shellcheck disable=SC2086
for src in src/pvrtc_decode.c src/pvrtc_encode.c src/pvrtc_common.c \
           src/pvrtc_pvr.c; do
    obj="$OUT/obj/$(basename "$src" .c).o"
    "$CC" -std=c99 $CFLAGS -Wall -Wextra -Iinclude -Isrc -c "$src" -o "$obj"
done

if command -v llvm-ar >/dev/null 2>&1; then
    AR=llvm-ar
elif command -v ar >/dev/null 2>&1; then
    AR=ar
else
    AR=""
fi
if [ -n "$AR" ]; then
    "$AR" rcs "$OUT/libpvrtc.a" "$OUT"/obj/*.o
fi

# shellcheck disable=SC2086
"$CC" -std=c99 $CFLAGS -Wall -Wextra -Iinclude -Isrc \
    cli/pvrtc_main.c src/pvrtc_image.c "$OUT/libpvrtc.a" -o "$OUT/pvrtc" $LIBM

if [ -n "$AR" ]; then
    echo "built $OUT/pvrtc and $OUT/libpvrtc.a"
else
    echo "built $OUT/pvrtc (no archiver found, static library skipped)"
fi
