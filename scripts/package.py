#!/usr/bin/env python3
"""Stage the text files of an AFP Browser release.

  package.py OUTPUT --version V --mdns-commit C --source-url U

Writes two copies of each document:

  OUTPUT/mac/Read Me, License, Apple Public Source License
      Mac OS Roman with CR line ends, for the HFS image. The Read Me's
      paragraphs and list items are unwrapped so SimpleText wraps them.
  OUTPUT/text/README.txt, LICENSE.txt, APSL-2.0.txt
      UTF-8 with LF line ends, for reading on other systems.

The sources are dist/read-me.txt and dist/notices.txt, the LICENSE file,
and the APPLE_LICENSE file of the mDNSResponder submodule. @VERSION@,
@MDNS_COMMIT@, and @SOURCE_URL@ are replaced, and every heading underline
is made as long as its heading.
"""

import argparse
import re
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SIMPLETEXT_LIMIT = 32000  # SimpleText opens at most 32 KB of text
UNDERLINE = re.compile(r"(=+|-+)")
ITEM = re.compile(r"(- |\d+\. )")


def substitute(text: str, values: dict) -> str:
    for key, value in values.items():
        text = text.replace(f"@{key}@", value)
    leftover = re.search(r"@[A-Z_]+@", text)
    if leftover:
        raise SystemExit(f"unreplaced placeholder {leftover.group()}")
    lines = text.split("\n")
    for index in range(1, len(lines)):
        if UNDERLINE.fullmatch(lines[index]) and lines[index - 1].strip():
            lines[index] = lines[index][0] * len(lines[index - 1])
    return "\n".join(lines)


def unwrap(text: str) -> str:
    """Join each paragraph or list item into one line."""
    parts = re.split(r"(\n{2,})", text.strip("\n"))
    for part_index in range(0, len(parts), 2):
        block = parts[part_index]
        items = []
        lines = block.split("\n")
        for index, line in enumerate(lines):
            starts_item = (index == 0 or ITEM.match(line)
                           or UNDERLINE.fullmatch(line)
                           or UNDERLINE.fullmatch(lines[index - 1]))
            if starts_item:
                items.append(line)
            else:
                items[-1] += " " + line.strip()
        parts[part_index] = "\n".join(items)
    return "".join(parts) + "\n"


def write_mac(path: Path, text: str) -> None:
    try:
        data = text.replace("\n", "\r").encode("mac_roman")
    except UnicodeEncodeError as error:
        raise SystemExit(f"{path.name}: {error}") from None
    if len(data) > SIMPLETEXT_LIMIT:
        raise SystemExit(f"{path.name}: {len(data)} bytes; SimpleText opens "
                         f"at most {SIMPLETEXT_LIMIT}")
    path.write_bytes(data)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", type=Path)
    parser.add_argument("--version", required=True)
    parser.add_argument("--mdns-commit", required=True)
    parser.add_argument("--source-url", required=True)
    args = parser.parse_args()
    values = {"VERSION": args.version, "MDNS_COMMIT": args.mdns_commit,
              "SOURCE_URL": args.source_url}

    def source(name: str) -> str:
        return (ROOT / name).read_text(encoding="utf-8")

    read_me = substitute(source("dist/read-me.txt"), values)
    license_text = substitute(
        "AFP Browser license\n===\n\n" + source("LICENSE")
        + "\n\n" + source("dist/notices.txt"), values)
    apsl = source("submodules/mDNSResponder/APPLE_LICENSE").replace("\r\n", "\n")

    mac, text = args.output / "mac", args.output / "text"
    for directory in (mac, text):
        directory.mkdir(parents=True, exist_ok=True)
    write_mac(mac / "Read Me", unwrap(read_me))
    write_mac(mac / "License", license_text)
    write_mac(mac / "Apple Public Source License", apsl)
    (text / "README.txt").write_text(read_me, encoding="utf-8")
    (text / "LICENSE.txt").write_text(license_text, encoding="utf-8")
    (text / "APSL-2.0.txt").write_text(apsl, encoding="utf-8")


if __name__ == "__main__":
    main()
