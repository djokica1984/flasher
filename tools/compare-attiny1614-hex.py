#!/usr/bin/env python3
"""Compare two Intel HEX flash images, reporting the first mismatch."""

from __future__ import annotations

import argparse
import sys
from pathlib import Path


def memory(path: Path) -> dict[int, int]:
    result: dict[int, int] = {}
    base = 0
    eof = False
    for number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if eof:
            raise ValueError(f"{path}:{number}: data after EOF")
        if not line.startswith(":"):
            raise ValueError(f"{path}:{number}: invalid Intel HEX")
        record = bytes.fromhex(line[1:])
        if len(record) < 5 or len(record) != record[0] + 5 or sum(record) & 0xff:
            raise ValueError(f"{path}:{number}: invalid length or checksum")
        count = record[0]
        address = (record[1] << 8) | record[2]
        kind = record[3]
        payload = record[4:-1]
        if kind == 0:
            for offset, value in enumerate(payload):
                result[base + address + offset] = value
        elif kind == 1 and count == 0 and address == 0:
            eof = True
        elif kind in (2, 4) and count == 2 and address == 0:
            base = int.from_bytes(payload, "big") << (4 if kind == 2 else 16)
    if not eof:
        raise ValueError(f"{path}: missing EOF")
    return result


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("expected", type=Path)
    parser.add_argument("actual", type=Path)
    args = parser.parse_args()
    try:
        expected = memory(args.expected)
        actual = memory(args.actual)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    mismatches = []
    for address in sorted(expected):
        if expected.get(address, 0xff) != actual.get(address, 0xff):
            mismatches.append(address)
    if mismatches:
        address = mismatches[0]
        print(
            f"Mismatch at 0x{address:04X}: "
            f"expected 0x{expected.get(address, 0xff):02X}, "
            f"actual 0x{actual.get(address, 0xff):02X}",
            file=sys.stderr,
        )
        print(f"{len(mismatches)} mismatched byte addresses", file=sys.stderr)
        ranges = []
        start = previous = mismatches[0]
        for current in mismatches[1:] + [mismatches[-1] + 2]:
            if current != previous + 1:
                ranges.append((start, previous))
                start = current
            previous = current
        print("Mismatch ranges: " + ", ".join(
            f"0x{first:04X}-0x{last:04X}" for first, last in ranges
        ), file=sys.stderr)
        return 1
    print("Combined image matches all read-back bytes.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
