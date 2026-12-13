#!/bin/bash
# Select the interface set linked into this project's Retro68 toolchain.
#
#   mixed        68K on Multiversal, PowerPC on Universal Interfaces (default;
#                what scripts/build.sh requires)
#   multiversal  both targets on Multiversal (Retro68's original state)
#
# The PowerPC libretrocrt is rebuilt against the selected PowerPC headers;
# Retro68 requires that after every PowerPC interface switch. The 68K target
# stays on Multiversal in both modes, so its runtime is left alone.
set -eu

mode=${1:-mixed}
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
retro68_source=${RETRO68_SOURCE_DIR:-$project_dir/../Retro68}
retro68_build="$project_dir/build/retro68"
toolchain="$retro68_build/toolchain"
importer="$retro68_source/interfaces-and-libraries.sh"

case "$mode" in
    mixed|multiversal) ;;
    *) echo "usage: $0 [mixed|multiversal]" >&2; exit 2 ;;
esac

test -f "$importer"
test -x "$toolchain/bin/powerpc-apple-macos-gcc"
test -d "$toolchain/multiversal/CIncludes"
test -f "$retro68_build/build-target-ppc/build.ninja"
if [ "$mode" = mixed ] && [ ! -f "$toolchain/universal/CIncludes/OpenTransport.h" ]; then
    echo "Universal Interfaces are not imported; run scripts/import-mpw-interfaces.sh" >&2
    exit 1
fi

export PATH="$toolchain/bin:$PATH"
# Retro68's script is written to be sourced; it then only defines functions.
PREFIX="$toolchain"
# shellcheck source=/dev/null
. "$importer"
set +e  # Retro68's helpers expect to ignore some failures (see below).

unlinkInterfacesAndLibraries
BUILD_68K=true BUILD_PPC=false
linkInterfacesAndLibraries multiversal
if [ "$mode" = mixed ]; then
    # The PowerPC half of linkInterfacesAndLibraries, keeping the shared
    # RIncludes on Multiversal. removeConflictingHeaders reports a harmless
    # error on case-insensitive file systems after its first run.
    ln -sf ../RIncludes "$PREFIX/powerpc-apple-macos/RIncludes"
    removeConflictingHeaders "$PREFIX/powerpc-apple-macos/include" 2>/dev/null
    linkThings "../../universal/CIncludes" "$PREFIX/powerpc-apple-macos/include" "*.h"
    linkThings "../../universal/libppc" "$PREFIX/powerpc-apple-macos/lib" "*.a"
else
    BUILD_68K=false BUILD_PPC=true
    linkInterfacesAndLibraries multiversal
fi
set -e

log="$retro68_build/retrocrt-ppc.log"
cmake --build "$retro68_build/build-target-ppc" --target retrocrt --clean-first > "$log" 2>&1 || {
    tail -n 40 "$log" >&2
    exit 1
}
cp "$retro68_build/build-target-ppc/libretro/libretrocrt.a" \
    "$toolchain/powerpc-apple-macos/lib/libretrocrt.a"

test -L "$toolchain/m68k-apple-macos/include/Multiverse.h"
if [ "$mode" = mixed ]; then
    test ! -e "$toolchain/powerpc-apple-macos/include/Multiverse.h"
    test -e "$toolchain/powerpc-apple-macos/include/OpenTransport.h"
else
    test -L "$toolchain/powerpc-apple-macos/include/Multiverse.h"
fi
echo "Interfaces: $mode (PowerPC libretrocrt rebuilt; log: $log)"
