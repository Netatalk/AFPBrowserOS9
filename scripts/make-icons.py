#!/usr/bin/env python3
"""Convert src/rsrc/icon.txt into Rez 'ICN#' and 'ics#' resources."""

import sys

SIZES = {"ICN#": 32, "ics#": 16}


def read_icons(path):
    icons, current = {}, None
    for line in open(path, encoding="ascii"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        if line.startswith("["):
            kind, resource_id = line[1:-1].split()
            current = icons.setdefault((kind, int(resource_id)), [])
        else:
            current.append([c == "#" for c in line])
    for (kind, _), rows in icons.items():
        size = SIZES[kind]
        if len(rows) != size or any(len(row) != size for row in rows):
            raise SystemExit(f"{kind} must be {size}x{size} pixels")
    return icons


def mask(rows):
    """Every pixel not reachable from the edge through white pixels."""
    size = len(rows)
    outside = [[False] * size for _ in range(size)]
    stack = [(x, y) for x in range(size) for y in (0, size - 1)]
    stack += [(x, y) for y in range(size) for x in (0, size - 1)]
    while stack:
        x, y = stack.pop()
        if 0 <= x < size and 0 <= y < size and not outside[y][x] and not rows[y][x]:
            outside[y][x] = True
            stack += [(x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)]
    return [[not cell for cell in row] for row in outside]


def hex_rows(rows):
    for row in rows:
        value = 0
        for cell in row:
            value = (value << 1) | cell
        yield f"{value:0{len(row) // 4}X}"


def main():
    source, output = sys.argv[1:3]
    with open(output, "w", encoding="ascii") as rez:
        rez.write(f"/* Generated from {source.split('/')[-1]} by make-icons.py. */\n")
        for (kind, resource_id), rows in sorted(read_icons(source).items()):
            rez.write(f"data '{kind}' ({resource_id}) {{\n")
            for line in list(hex_rows(rows)) + list(hex_rows(mask(rows))):
                rez.write(f'    $"{line}"\n')
            rez.write("};\n")


if __name__ == "__main__":
    main()
