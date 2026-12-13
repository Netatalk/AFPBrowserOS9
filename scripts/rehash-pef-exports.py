#!/usr/bin/env python3
"""Rebuild MakePEF's export chains using the slot calculation required by CFM."""

import argparse
from pathlib import Path
import struct


def rehash(data: bytearray) -> int:
    if data[:12] != b"Joy!peffpwpc":
        raise ValueError("expected a PowerPC PEF")

    section_count, = struct.unpack_from(">H", data, 32)
    for section in range(section_count):
        header = 40 + 28 * section
        if data[header + 24] == 4:
            loader_size, loader = struct.unpack_from(">II", data, header + 16)
            break
    else:
        raise ValueError("missing PEF loader section")

    hash_offset, power, count = struct.unpack_from(">III", data, loader + 44)
    slots = 1 << power
    hash_base = loader + hash_offset
    key_base = hash_base + 4 * slots
    symbol_base = key_base + 4 * count
    if symbol_base + 10 * count > loader + loader_size:
        raise ValueError("export tables extend beyond the loader section")

    chains = [[] for _ in range(slots)]
    for index in range(count):
        key, = struct.unpack_from(">I", data, key_base + 4 * index)
        symbol = symbol_base + 10 * index
        slot = (key ^ (key >> power)) & (slots - 1)
        chains[slot].append((key, data[symbol:symbol + 10]))

    index = 0
    for slot, chain in enumerate(chains):
        struct.pack_into(">I", data, hash_base + 4 * slot, (len(chain) << 18) | index)
        for key, symbol in chain:
            struct.pack_into(">I", data, key_base + 4 * index, key)
            start = symbol_base + 10 * index
            data[start:start + 10] = symbol
            index += 1
    return count


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    data = bytearray(args.input.read_bytes())
    count = rehash(data)
    args.output.write_bytes(data)
    print(f"Rebuilt CFM hash chains for {count} exports")


if __name__ == "__main__":
    main()
