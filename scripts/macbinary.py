#!/usr/bin/env python3
"""Finish and verify the MacBinary II files that scripts/build.sh produces.

  macbinary.py finish FILE [--name NAME] [--bundle]
      Rename the file inside the MacBinary header and/or set the Finder's
      hasBundle flag, then recompute the header CRC.
  macbinary.py check-rdev FILE --pack PACK.flt --pef BRIDGE.pef
                        --version VERSION --mdns-commit COMMIT
      Verify the AFP Browser Chooser extension.
"""

import argparse
import binascii
from pathlib import Path
import struct
import sys

HAS_BUNDLE = 0x2000
CHOOSER_HEADER = bytes.fromhex("600E 0001 5041434B F000 0001 0C02B800")
RES_LOCKED, RES_PURGEABLE = 0x10, 0x20


def split(data: bytes):
    if len(data) < 128 or data[0] != 0 or data[74] != 0 or data[82] != 0:
        raise SystemExit("not a MacBinary file")
    if binascii.crc_hqx(data[:124], 0) != struct.unpack_from(">H", data, 124)[0]:
        raise SystemExit("MacBinary header CRC mismatch")
    data_size, resource_size = struct.unpack_from(">II", data, 83)
    data_start = 128
    resource_start = data_start + (data_size + 127) // 128 * 128
    return (data[data_start:data_start + data_size],
            data[resource_start:resource_start + resource_size])


def finish(path: Path, name, bundle: bool) -> None:
    data = bytearray(path.read_bytes())
    split(data)
    if name is not None:
        encoded = name.encode("mac_roman")
        if not 0 < len(encoded) <= 31:
            raise SystemExit("Mac file names are 1 to 31 bytes")
        data[1:65] = bytes([len(encoded)]) + encoded.ljust(63, b"\0")
    if bundle:
        flags = (data[73] << 8 | data[101]) | HAS_BUNDLE
        data[73], data[101] = flags >> 8, flags & 0xFF
    struct.pack_into(">H", data, 124, binascii.crc_hqx(bytes(data[:124]), 0))
    path.write_bytes(data)


def resources(fork: bytes):
    """Map (type, id) to (attributes, data) for a resource fork."""
    data_offset, map_offset = struct.unpack_from(">II", fork, 0)
    type_list = map_offset + struct.unpack_from(">H", fork, map_offset + 24)[0]
    result = {}
    type_count = struct.unpack_from(">H", fork, type_list)[0] + 1
    for index in range(type_count):
        kind, count, refs = struct.unpack_from(">4sHH", fork, type_list + 2 + 8 * index)
        for ref in range(count + 1):
            entry = type_list + refs + 12 * ref
            resource_id, _, attributes_and_offset = struct.unpack_from(">hHI", fork, entry)
            start = data_offset + (attributes_and_offset & 0xFFFFFF)
            length, = struct.unpack_from(">I", fork, start)
            result[(kind.decode("mac_roman"), resource_id)] = (
                attributes_and_offset >> 24, fork[start + 4:start + 4 + length])
    return result


def check_rdev(path: Path, pack: Path, pef: Path, version: str, mdns_commit: str) -> None:
    data = path.read_bytes()
    data_fork, resource_fork = split(data)
    problems = []

    def expect(condition, message):
        if not condition:
            problems.append(message)

    expect(data[65:73] == b"RDEVAFBR", "type/creator is not RDEV/AFBR")
    expect((data[73] << 8 | data[101]) & HAS_BUNDLE, "hasBundle is clear")
    expect(data_fork == pef.read_bytes(), "data fork is not the bridge PEF")
    found = resources(resource_fork)
    attributes, package = found.get(("PACK", -4096), (0, b""))
    expect(package == CHOOSER_HEADER + pack.read_bytes(),
           "PACK -4096 is not the Chooser header plus the flat code")
    expect(attributes & (RES_LOCKED | RES_PURGEABLE) == RES_LOCKED | RES_PURGEABLE,
           "PACK -4096 is not locked and purgeable")
    for resource_id, text in ((-4093, b"Connect"), (-4092, b"Refresh"),
                              (-4091, b"AFP Servers")):
        expect(found.get(("STR ", resource_id), (0, b""))[1] == bytes([len(text)]) + text,
               f"STR {resource_id} is not {text.decode()}")
    for vers_id in (1, 2):
        vers = found.get(("vers", vers_id), (0, b"\0" * 7))[1]
        expect(vers[7:7 + vers[6]] == version.encode("ascii"),
               f"vers {vers_id} is not version {version}")
    # The Apple Public Source License's source notice (section 2.3), in
    # the resource fork and in the bridge that holds the APSL code.
    notice = found.get(("TEXT", -4070), (0, b""))[1]
    expect(b"Apple Public Source License" in notice and mdns_commit.encode() in notice,
           "TEXT -4070 is not the source notice with the mDNSResponder commit")
    expect(b"Apple Public Source License" in data_fork,
           "the bridge PEF has no source notice")
    for key in (("BNDL", 128), ("FREF", 128), ("ICN#", 128), ("ics#", 128),
                ("AFBR", 0),
                ("DLOG", -4080), ("DITL", -4080), ("ALRT", -4079), ("DITL", -4079)):
        expect(key in found, f"missing {key[0]} {key[1]}")
    # Connect's messages (src/pack/connect.c): eight strings, the server
    # name in Mac OS Roman curly quotes.
    messages = found.get(("STR#", -4080), (0, b"\0\0"))[1]
    strings, offset = [], 2
    for _ in range(int.from_bytes(messages[:2], "big")):
        strings.append(messages[offset + 1:offset + 1 + messages[offset]])
        offset += 1 + messages[offset]
    expect(len(strings) == 8, "STR# -4080 does not hold eight messages")
    expect(len(strings) > 1 and b"\xd2^0\xd3" in strings[1],
           "STR# -4080 does not quote ^0 with Mac OS Roman curly quotes")
    # A 'cfrg' would make the Code Fragment Manager treat the extension as
    # a shared library; the package loads the data fork by file spec.
    expect(not any(kind == "cfrg" for kind, _ in found), "unexpected cfrg resource")
    if problems:
        raise SystemExit(f"{path}: " + "; ".join(problems))
    print(f"Verified {path.name}: PACK -4096 ({len(package)} bytes), "
          f"bridge PEF data fork ({len(data_fork)} bytes), {len(found)} resources")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    finish_parser = commands.add_parser("finish")
    finish_parser.add_argument("file", type=Path)
    finish_parser.add_argument("--name")
    finish_parser.add_argument("--bundle", action="store_true")
    check = commands.add_parser("check-rdev")
    check.add_argument("file", type=Path)
    check.add_argument("--pack", type=Path, required=True)
    check.add_argument("--pef", type=Path, required=True)
    check.add_argument("--version", required=True)
    check.add_argument("--mdns-commit", required=True)
    args = parser.parse_args()
    if args.command == "finish":
        finish(args.file, args.name, args.bundle)
    else:
        check_rdev(args.file, args.pack, args.pef, args.version, args.mdns_commit)


if __name__ == "__main__":
    sys.exit(main())
