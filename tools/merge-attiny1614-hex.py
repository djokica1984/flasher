#!/usr/bin/env python3
"""Merge a bootloader HEX below 0x1000 with an application HEX above 0x1000."""

from __future__ import annotations

import argparse
from pathlib import Path


APP_START = 0x1000


def parse_hex(path: Path, application: bool) -> dict[int, int]:
    memory: dict[int, int] = {}
    base = 0
    eof = False
    for number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if eof:
            raise ValueError(f"{path}: data after EOF")
        if not line.startswith(":"):
            raise ValueError(f"{path}:{number}: invalid Intel HEX line")
        record = bytes.fromhex(line[1:])
        if len(record) < 5 or len(record) != record[0] + 5 or sum(record) & 0xff:
            raise ValueError(f"{path}:{number}: invalid length or checksum")
        count = record[0]
        address = (record[1] << 8) | record[2]
        kind = record[3]
        payload = record[4:-1]
        if kind == 0:
            for offset, value in enumerate(payload):
                position = base + address + offset
                if application and position < APP_START:
                    continue
                if position in memory:
                    raise ValueError(f"{path}:{number}: duplicate address 0x{position:04X}")
                memory[position] = value
        elif kind == 1 and count == 0 and address == 0:
            eof = True
        elif kind in (2, 4) and count == 2 and address == 0:
            base = int.from_bytes(payload, "big") << (4 if kind == 2 else 16)
        elif kind in (3, 5) and count == 4 and address == 0:
            continue
        else:
            raise ValueError(f"{path}:{number}: unsupported Intel HEX record")
    if not eof:
        raise ValueError(f"{path}: missing EOF")
    return memory


def write_hex(path: Path, first: dict[int, int], second: dict[int, int]) -> None:
    memory = dict(first)
    for address, value in second.items():
        if address in memory:
            raise ValueError(f"overlap at 0x{address:04X}")
        memory[address] = value

    lines = []
    address = 0
    while address <= max(memory):
        if address not in memory:
            address += 1
            continue
        data = bytearray()
        while len(data) < 16 and address + len(data) in memory:
            data.append(memory[address + len(data)])
        record_address = address
        record = bytes([len(data), (address >> 8) & 0xff, address & 0xff, 0]) + data
        checksum = (-sum(record)) & 0xff
        lines.append(":" + (record + bytes([checksum])).hex().upper())
        address = record_address + len(data)
    lines.append(":00000001FF")
    path.write_text("\n".join(lines) + "\n", encoding="ascii")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bootloader", type=Path)
    parser.add_argument("application", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    try:
        boot = parse_hex(args.bootloader, application=False)
        app = parse_hex(args.application, application=True)
        write_hex(args.output, boot, app)
    except (OSError, ValueError) as exc:
        print(f"ERROR: {exc}", file=__import__("sys").stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
