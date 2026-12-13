#!/usr/bin/env python3
"""Check a PowerPC PEF's exports, CFM init/term vectors, and imports.

Exits non-zero unless the exports are exactly those named with --export,
CFM can find each one through the export hash table, and (with --hooks)
both the initialization and termination vectors are set.
"""

import argparse
from pathlib import Path
import struct


def pef_hash(name: bytes) -> int:
    """The export hash key from Apple's PEF specification (signed SInt32
    arithmetic, so >> is an arithmetic shift)."""
    value = 0
    for byte in name:
        value = ((value << 1) - (value >> 16)) ^ byte
        value = (value + 0x80000000) % 0x100000000 - 0x80000000
    return (len(name) << 16) | ((value ^ (value >> 16)) & 0xFFFF)


def c_string(data: bytes, offset: int) -> str:
    return data[offset:data.index(b"\0", offset)].decode("mac_roman")


def inspect(data: bytes):
    if data[:12] != b"Joy!peffpwpc":
        raise SystemExit("not a PowerPC PEF container")
    section_count, = struct.unpack_from(">H", data, 32)
    for section in range(section_count):
        header = 40 + 28 * section
        if data[header + 24] == 4:
            loader, = struct.unpack_from(">I", data, header + 20)
            break
    else:
        raise SystemExit("missing PEF loader section")

    (_, _, init_section, _, term_section, _, library_count, _, _, _,
     strings, hash_offset, power, export_count) = struct.unpack_from(
        ">iIiIiIIIIIIIII", data, loader)
    strings += loader
    libraries = []
    for index in range(library_count):
        name, = struct.unpack_from(">I", data, loader + 56 + 24 * index)
        libraries.append(c_string(data, strings + name))

    slots = 1 << power
    hash_base = loader + hash_offset
    key_base = hash_base + 4 * slots
    symbol_base = key_base + 4 * export_count
    exports = {}
    for index in range(export_count):
        key, = struct.unpack_from(">I", data, key_base + 4 * index)
        class_and_name, = struct.unpack_from(">I", data, symbol_base + 10 * index)
        offset = strings + (class_and_name & 0xFFFFFF)
        exports[data[offset:offset + (key >> 16)]] = (index, key)

    unreachable = []
    for name, (index, key) in exports.items():
        slot = (key ^ (key >> power)) & (slots - 1)
        chain, = struct.unpack_from(">I", data, hash_base + 4 * slot)
        first, count = chain & 0x3FFFF, chain >> 18
        if key != pef_hash(name) or not first <= index < first + count:
            unreachable.append(name.decode("mac_roman"))
    names = sorted(name.decode("mac_roman") for name in exports)
    return names, unreachable, libraries, init_section >= 0, term_section >= 0


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pef", type=Path)
    parser.add_argument("--export", action="append", default=[], dest="exports")
    parser.add_argument("--hooks", action="store_true",
                        help="require CFM init and term vectors")
    args = parser.parse_args()

    names, unreachable, libraries, has_init, has_term = inspect(
        args.pef.read_bytes())
    problems = []
    if names != sorted(args.exports):
        problems.append(f"exports {names}, expected {sorted(args.exports)}")
    if unreachable:
        problems.append(f"not found through the hash table: {unreachable}")
    if args.hooks and not (has_init and has_term):
        problems.append(f"CFM vectors: init={has_init} term={has_term}")
    if problems:
        raise SystemExit(f"{args.pef}: " + "; ".join(problems))
    print(f"{args.pef.name}: {len(names)} exports reachable; "
          f"init={has_init} term={has_term}; imports {', '.join(libraries)}")


if __name__ == "__main__":
    main()
