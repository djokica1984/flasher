#!/usr/bin/env python3
"""Build the two-node FT232 addressable-UART proof of concept."""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
BOOT = ROOT / "andruino" / "attiny1614" / "AddressableBootloader"
LIBRARIES = ROOT / "andruino" / "attiny1614" / "libraries"


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check_boot_hex(path: Path) -> None:
    base = 0
    eof = False
    data = {}
    for line in path.read_text(encoding="ascii").splitlines():
        if eof or not line.startswith(":"):
            raise ValueError("invalid bootloader HEX record")
        record = bytes.fromhex(line[1:])
        if len(record) < 5 or len(record) != record[0] + 5 or sum(record) & 0xff:
            raise ValueError("invalid bootloader HEX length or checksum")
        count = record[0]
        address = (record[1] << 8) | record[2]
        kind = record[3]
        payload = record[4:-1]
        if kind == 0:
            for offset, value in enumerate(payload):
                position = base + address + offset
                if position >= 0x1000:
                    raise ValueError("bootloader exceeds 0x1000")
                if position in data:
                    raise ValueError("bootloader contains overlapping records")
                data[position] = value
        elif kind == 1 and count == 0 and address == 0:
            eof = True
        elif kind in (2, 4) and count == 2 and address == 0:
            base = int.from_bytes(payload, "big") << (4 if kind == 2 else 16)
        elif kind in (3, 5) and count == 4 and address == 0:
            entry = (int.from_bytes(payload[:2], "big") * 16 +
                     int.from_bytes(payload[2:], "big")) if kind == 3 else int.from_bytes(payload, "big")
            if entry != 0:
                raise ValueError("unexpected bootloader entry address")
        else:
            raise ValueError("unsupported bootloader HEX record")
    if not eof or 0 not in data or 1 not in data or (data[0] == 0xff and data[1] == 0xff):
        raise ValueError("bootloader is missing reset vector or EOF")


def find_tools(avr_bin: Path | None) -> tuple[Path, Path]:
    if avr_bin:
        gcc = avr_bin / "avr-gcc.exe"
        objcopy = avr_bin / "avr-objcopy.exe"
        if not gcc.is_file():
            gcc = avr_bin / "avr-gcc"
        if not objcopy.is_file():
            objcopy = avr_bin / "avr-objcopy"
    else:
        local = Path.home().parent / Path.home().name / "AppData" / "Local" / "Arduino15" / "packages"
        candidates = list(local.glob("arduino/tools/avr-gcc/*/bin/avr-gcc.exe"))
        candidates += list(local.glob("DxCore/tools/avr-gcc/*/bin/avr-gcc.exe"))
        if not candidates:
            raise ValueError("avr-gcc was not found; pass --avr-bin")
        gcc = candidates[0]
        objcopy = gcc.with_name("avr-objcopy.exe")
    if not gcc.is_file() or not objcopy.is_file():
        raise ValueError("avr-gcc or avr-objcopy was not found")
    return gcc, objcopy


def find_arduino_cli(explicit: str) -> str:
    if explicit:
        return explicit
    candidates = [
        Path("C:/Program Files/Arduino IDE/resources/app/lib/backend/resources/arduino-cli.exe"),
        Path.home() / "bin" / "arduino-cli",
    ]
    for candidate in candidates:
        if candidate.is_file():
            return str(candidate)
    return "arduino-cli"


def run(command: list[str]) -> None:
    subprocess.run(command, check=True)


def build(output: Path, avr_bin: Path | None, arduino_cli: str) -> None:
    gcc, objcopy = find_tools(avr_bin)
    cli = find_arduino_cli(arduino_cli)
    output.mkdir(parents=True, exist_ok=False)

    with tempfile.TemporaryDirectory(prefix="attiny1614-uart-poc-") as directory:
        temporary = Path(directory)
        for node in (1, 2):
            target = output / f"node-{node}"
            target.mkdir()

            elf = temporary / f"boot-node-{node}.elf"
            boot = target / "bootloader.hex"
            run([
                str(gcc), "-mmcu=attiny1614", "-Os", "-flto",
                "-ffunction-sections", "-fdata-sections", "-Wall",
                "-Wextra", "-Werror",                 "-DF_CPU=20000000UL",
                f"-DNODE_ADDRESS={node}",
                "-DANDRUINO_UNSAFE_EXPERIMENTAL_BOOT_BUILD",
                "-Wl,--gc-sections", "-Wl,--relax",
                str(BOOT / "main.c"), str(BOOT / "protocol.c"), "-o", str(elf),
            ])
            run([str(objcopy), "-O", "ihex", "-j", ".text", "-j", ".data", str(elf), str(boot)])
            check_boot_hex(boot)

            sketch_source = ROOT / "andruino" / "attiny1614" / f"BlinkNode{node}" / f"BlinkNode{node}.ino"
            sketch_dir = temporary / f"BlinkNode{node}"
            sketch_dir.mkdir()
            sketch = sketch_dir / sketch_source.name
            shutil.copy2(sketch_source, sketch)

            app_dir = temporary / f"app-node-{node}-output"
            fqbn = (
                "megaTinyCore:megaavr:atxy4o:"
                "chip=1614,clocko=20internal,bodvoltage=4v2,"
                "bodmode=enabled,bootloaderuart=default,"
                "resetpinopti=UPDI,entrycond=all"
            )
            run([
                cli, "compile", "--fqbn", fqbn,
                "--libraries", str(LIBRARIES),
                "--build-property", "build.text_section_start=.text=0x1000",
                "--build-property", "upload.maximum_size=12288",
                "--build-property",
                f"compiler.cpp.extra_flags=-DANDRUINO_UART_BOOT=1 -DNODE_ADDRESS={node}",
                "--output-dir", str(app_dir), str(sketch),
            ])
            app = target / "application.hex"
            shutil.copyfile(app_dir / f"{sketch_source.name}.hex", app)

            manifest = {
                "format": 1,
                "status": "UNVERIFIED_TWO_NODE_POC",
                "mcu": "attiny1614",
                "node": node,
                "boot_start": "0x0000",
                "application_start": "0x1000",
                "bootloader_sha256": digest(boot),
                "application_sha256": digest(app),
                "application_source_sha256": digest(sketch_source),
                "megaTinyCore": "2.6.11",
            }
            (target / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n", encoding="ascii")
            print(f"Built two-node POC node {node}: {target}", flush=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--avr-bin", type=Path)
    parser.add_argument("--arduino-cli", default="")
    parser.add_argument("--output-dir", type=Path, required=True)
    args = parser.parse_args()
    try:
        build(args.output_dir, args.avr_bin, args.arduino_cli)
    except (OSError, ValueError, subprocess.CalledProcessError) as exc:
        print(f"ERROR: POC build failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
