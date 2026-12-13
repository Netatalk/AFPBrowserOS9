#!/bin/sh
# Prepare the developer's own copy of Apple's MPW Universal Interfaces for
# Retro68 in the ignored build tree, then select the project's mixed
# configuration (68K Multiversal, PowerPC Universal). Apple's headers and
# libraries are never copied into the repository.
#
#   MPW_GM_ROOT=/path/to/MPW-GM sh scripts/import-mpw-interfaces.sh
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
retro68_source=${RETRO68_SOURCE_DIR:-$project_dir/../Retro68}
if [ -z "${MPW_GM_ROOT:-}" ]; then
    echo "Set MPW_GM_ROOT to your MPW installation (the folder that contains" >&2
    echo "'Interfaces&Libraries'); see docs/development-environment.md" >&2
    exit 2
fi
mpw_root=$MPW_GM_ROOT
interfaces="$mpw_root/Interfaces&Libraries"
toolchain="$project_dir/build/retro68/toolchain"
importer="$retro68_source/interfaces-and-libraries.sh"
log="$project_dir/build/retro68/mpw-interfaces-import.log"

require() {
    test "$1" "$2" || { echo "Missing $2" >&2; exit 1; }
}
require -x "$toolchain/bin/m68k-apple-macos-gcc"
require -x "$toolchain/bin/powerpc-apple-macos-gcc"
require -f "$importer"
test -f "$interfaces/Interfaces/CIncludes/OpenTransport.h" || {
    echo "No Universal Interfaces under $interfaces" >&2
    exit 1
}
require -f "$interfaces/Interfaces/CIncludes/OpenTptInternet.h"
require -f "$interfaces/Interfaces/CIncludes/OpenTptClient.h"
require -f "$interfaces/Libraries/SharedLibraries/InterfaceLib"
require -f "$interfaces/Libraries/PPCLibraries/OpenTransportAppPPC.o"

export PATH="$toolchain/bin:$PATH"

restore_multiversal() {
    bash "$importer" "$toolchain" --multiversal true true false >> "$log" 2>&1
}
trap restore_multiversal EXIT

if ! bash "$importer" "$toolchain" "$interfaces" true true false > "$log" 2>&1; then
    tail -n 40 "$log" >&2
    exit 1
fi

restore_multiversal
trap - EXIT

for header in OpenTransport.h OpenTptInternet.h OpenTptClient.h CodeFragments.h; do
    test -s "$toolchain/universal/CIncludes/$header"
done
for library in libInterfaceLib.a libOpenTransportLib.a libOpenTptInternetLib.a \
        libOpenTransportExtnPPC.a libTextCommon.a libUnicodeConverter.a; do
    test -s "$toolchain/universal/libppc/$library"
done
test -s "$toolchain/universal/libppc/libOpenTransportAppPPC.a"

echo "MPW Universal Interfaces imported into $toolchain/universal (log: $log)"
bash "$project_dir/scripts/select-interfaces.sh" mixed
