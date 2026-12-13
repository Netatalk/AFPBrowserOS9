#!/bin/sh
# Verify the installed toolchain from an independent project.
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
build_dir="$project_dir/build/retro68-check"
toolchain="$project_dir/build/retro68/toolchain"
test -x "$toolchain/bin/m68k-apple-macos-gcc"
test -x "$toolchain/bin/powerpc-apple-macos-gcc"
mkdir -p "$build_dir/source"

cat > "$build_dir/source/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.10)
project(AFPToolchainProbe C)
add_application(AFPToolchainProbe main.c)
EOF
cat > "$build_dir/source/main.c" <<'EOF'
int main(void) { return 0; }
EOF
cat > "$build_dir/source/check.r" <<'EOF'
data 'STR ' (128) { $"09 5265 7A20 636865 636B" }; /* Rez check */
EOF

for architecture in m68k powerpc; do
    case "$architecture" in
        m68k) cmake_file="$toolchain/m68k-apple-macos/cmake/retro68.toolchain.cmake" ;;
        powerpc) cmake_file="$toolchain/powerpc-apple-macos/cmake/retroppc.toolchain.cmake" ;;
    esac
    cmake -S "$build_dir/source" -B "$build_dir/$architecture" \
        -G Ninja -DCMAKE_TOOLCHAIN_FILE="$cmake_file"
    cmake --build "$build_dir/$architecture"
    file "$build_dir/$architecture/AFPToolchainProbe.bin"
done

"$toolchain/bin/Rez" -o "$build_dir/check.rsrc" "$build_dir/source/check.r"
resource_size=$(stat -f %z "$build_dir/check.rsrc/..namedfork/rsrc")
test "$resource_size" -gt 0
echo "Rez check resource fork: $resource_size bytes"
