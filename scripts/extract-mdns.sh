#!/bin/sh
# Export Apple's unmodified mDNSResponder-108.6 source into the ignored build
# tree, for comparison with the Retro68 port. The fork's port commit sits
# directly on top of this revision; the fork carries no upstream tags.
set -eu
project_dir=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd -P)
cd "$project_dir"
source_repo=${MDNS_SOURCE_REPO:-submodules/mDNSResponder}
tag=mDNSResponder-108.6
revision=f38fc7d5d02b073aa6afbe9a07c06d6308f9eda4
if [ "$(git -C "$source_repo" cat-file -t "$revision" 2>/dev/null)" != commit ]; then
    echo "$source_repo does not contain $tag ($revision)" >&2
    exit 1
fi
mkdir -p build
destination=build/mDNSResponder-108.6
if [ -e "$destination" ]; then
    echo "$destination already exists; leave it untouched" >&2
    exit 1
fi
temporary=$(mktemp -d build/.mdns.XXXXXX)
trap 'rm -rf "$temporary"' EXIT HUP INT TERM
git -C "$source_repo" archive --format=tar "$revision" | tar -xf - -C "$temporary"
test -f "$temporary/mDNSMacOS9/mDNS.mcp"
test -f "$temporary/mDNSMacOS9/README.txt"
mv "$temporary" "$destination"
trap - EXIT HUP INT TERM
echo "$tag ($revision) exported to $destination"
