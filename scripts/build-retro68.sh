#!/bin/sh
# Build the local Retro68 checkout into this project's ignored build directory.
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
source_dir=${RETRO68_SOURCE_DIR:-$project_dir/../Retro68}
if [ ! -f "$source_dir/build-toolchain.bash" ]; then
    echo "Retro68 source not found at $source_dir; set RETRO68_SOURCE_DIR to its checkout" >&2
    exit 1
fi
source_dir=$(CDPATH= cd -- "$source_dir" && pwd -P)
jobs=${RETRO68_JOBS:-4}

case "$jobs" in
    ''|*[!0-9]*) echo "RETRO68_JOBS must be a positive integer" >&2; exit 2 ;;
    0) echo "RETRO68_JOBS must be positive" >&2; exit 2 ;;
esac

test -f "$source_dir/multiversal/make-multiverse.rb" || {
    echo "Initialize the Retro68 multiversal submodule first" >&2
    exit 1
}

build_dir="$project_dir/build/retro68"
mkdir -p "$build_dir/host-bin"
if [ -e "$build_dir/toolchain" ]; then
    echo "$build_dir/toolchain already exists; refusing a fresh build that would replace it" >&2
    exit 1
fi

# Retro68 calls nproc; macOS has no nproc by default. Keep GCC's build bounded.
cat > "$build_dir/host-bin/nproc" <<EOF
#!/bin/sh
echo $jobs
EOF
chmod +x "$build_dir/host-bin/nproc"

PATH="$build_dir/host-bin:$PATH"
# Homebrew keeps these build tools in opt directories on both Intel and Apple Silicon.
if command -v brew >/dev/null 2>&1 && brew_prefix=$(brew --prefix); then
    for package in bison m4 texinfo; do
        if [ -d "$brew_prefix/opt/$package/bin" ]; then
            PATH="$brew_prefix/opt/$package/bin:$PATH"
        fi
    done
fi
export PATH
cd "$build_dir"
"$source_dir/build-toolchain.bash" --no-carbon --multiversal --ninja
