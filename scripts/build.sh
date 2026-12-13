#!/bin/sh
# Build AFP Browser: host tests, the 68K Chooser package, the PowerPC
# discovery bridge and diagnostic application, the packaged RDEV, and the
# release package. Outputs go to build/afp-browser. See
# docs/development-environment.md and docs/releasing.md.
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
cd "$project_dir"
toolchain="$project_dir/build/retro68/toolchain"
output="$project_dir/build/afp-browser"
# Where AFP Browser's source is published; the source notice and the
# Read Me name it.
source_url=https://github.com/Netatalk/afp-browser
export PATH="$toolchain/bin:$PATH"

if [ ! -f submodules/mDNSResponder/mDNSShared/dns_sd.h ]; then
    echo "mDNSResponder is missing: run 'git submodule update --init'" >&2
    exit 1
fi
if [ ! -x "$toolchain/bin/m68k-apple-macos-gcc" ]; then
    echo "Retro68 is not built: see docs/development-environment.md" >&2
    exit 1
fi
if [ ! -e "$toolchain/powerpc-apple-macos/include/OpenTransport.h" ] ||
   [ ! -e "$toolchain/m68k-apple-macos/include/Multiverse.h" ]; then
    echo "The toolchain needs 68K Multiversal and PowerPC Universal Interfaces:" >&2
    echo "run scripts/import-mpw-interfaces.sh (once) or scripts/select-interfaces.sh" >&2
    exit 1
fi

version=$(python3 -I scripts/version.py)
mdns_commit=$(git -C submodules/mDNSResponder rev-parse HEAD)

mkdir -p "$output" build/host
echo "== Host tests"
host_cc() {
    cc -std=c99 -Wall -Wextra -Werror -Isrc/common -Isrc/bridge "$@"
}
host_cc src/bridge/service_table_test.c src/bridge/service_table.c src/bridge/mac_roman.c \
    -o build/host/service-table-test
host_cc src/bridge/browse_test.c src/bridge/browse.c src/bridge/service_table.c \
    src/bridge/mac_roman.c -o build/host/browse-test
host_cc src/bridge/resolve_test.c src/bridge/resolve.c -o build/host/resolve-test
host_cc -Isrc/pack src/pack/afpx_record_test.c src/pack/afpx_record.c \
    -o build/host/afpx-record-test
build/host/service-table-test
build/host/browse-test
build/host/resolve-test
build/host/afpx-record-test

echo "== 68K Chooser package"
cmake -S src -B build/m68k -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$toolchain/m68k-apple-macos/cmake/retro68.toolchain.cmake" >/dev/null
cmake --build build/m68k

echo "== PowerPC bridge and diagnostics"
cmake -S src -B build/ppc -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake" >/dev/null
cmake --build build/ppc
bridge=build/ppc/bridge/AFPBridge.pef
# shellcheck disable=SC2046 # one --export argument per line of exports.txt
python3 -I scripts/check-pef.py "$bridge" --hooks \
    $(sed 's/^/--export /' src/bridge/exports.txt)

echo "== Packaging AFP Browser $version"
rdev="$output/AFP Browser.bin"
diagnostics="$output/AFP Browser Diagnostics.bin"
python3 -I scripts/make-icons.py src/rsrc/icon.txt "$output/icons.r"
python3 -I scripts/version.py rez "$output/vers.r"
Rez -I "$toolchain/RIncludes" \
    -D 'PACK_FILE="build/m68k/pack/PACK.flt"' \
    -D "ICONS_FILE=\"$output/icons.r\"" \
    -D "VERS_FILE=\"$output/vers.r\"" \
    -D "MDNS_COMMIT=\"$mdns_commit\"" \
    -D "SOURCE_URL=\"$source_url\"" \
    -t RDEV -c AFBR --data "$bridge" -o "$rdev" src/rsrc/afp-browser.r
python3 -I scripts/macbinary.py finish "$rdev" --name "AFP Browser" --bundle
python3 -I scripts/macbinary.py check-rdev "$rdev" \
    --pack build/m68k/pack/PACK.flt --pef "$bridge" \
    --version "$version" --mdns-commit "$mdns_commit"
cp build/ppc/diag/AFPBrowserDiagnostics.bin "$diagnostics"
python3 -I scripts/macbinary.py finish "$diagnostics" --name "AFP Browser Diagnostics"

# An HFS image with both files, for emulators. hfsutils keeps its current
# volume in $HOME/.hcwd; keep that inside the build tree.
image="$output/AFP Browser.dsk"
rm -f "$image"
dd if=/dev/zero of="$image" bs=1024 count=1440 2>/dev/null
HOME="$output" hformat -l "AFP Browser" "$image" >/dev/null
HOME="$output" hcopy -m "$rdev" ":AFP Browser"
HOME="$output" hcopy -m "$diagnostics" ":AFP Browser Diagnostics"
HOME="$output" hls -l
HOME="$output" humount
rm -f "$output/.hcwd"

echo "== Release package"
# The RDEV and its documents on an HFS image, and the same as MacBinary
# and plain text, zipped. See docs/releasing.md.
release="$output/release"
name="afp-browser-$version"
rm -rf "$release"
mkdir -p "$release/$name"
python3 -I scripts/package.py "$release/text" --version "$version" \
    --mdns-commit "$mdns_commit" --source-url "$source_url"
release_image="$release/$name/$name.dsk"
dd if=/dev/zero of="$release_image" bs=1024 count=1440 2>/dev/null
HOME="$release" hformat -l "AFP Browser $version" "$release_image" >/dev/null
HOME="$release" hcopy -m "$rdev" ":AFP Browser"
for document in "Read Me" "License" "Apple Public Source License"; do
    HOME="$release" hcopy -r "$release/text/mac/$document" ":$document"
    HOME="$release" hattrib -t TEXT -c ttxt ":$document"
done
HOME="$release" hls -l
HOME="$release" humount
rm -f "$release/.hcwd"
cp "$rdev" "$release/$name/AFP Browser.bin"
cp "$release/text/text/README.txt" "$release/text/text/LICENSE.txt" \
    "$release/text/text/APSL-2.0.txt" "$release/$name/"
rm -rf "$release/text"
(cd "$release" && zip -qrX "$name.zip" "$name")

echo "Built $rdev"
echo "      $diagnostics"
echo "      $image"
echo "      $release/$name.zip"
