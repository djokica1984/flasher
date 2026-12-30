#!/usr/bin/env python3
"""Windows COM utility for addressed Optiboot application selection and upload."""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import re
import sys
import time
from ctypes import wintypes
from pathlib import Path


class DCB(ctypes.Structure):
    _fields_ = [
        ("DCBlength", wintypes.DWORD),
        ("BaudRate", wintypes.DWORD),
        ("Flags", wintypes.DWORD),
        ("wReserved", wintypes.WORD),
        ("XonLim", wintypes.WORD),
        ("XoffLim", wintypes.WORD),
        ("ByteSize", ctypes.c_ubyte),
        ("Parity", ctypes.c_ubyte),
        ("StopBits", ctypes.c_ubyte),
        ("XonChar", ctypes.c_char),
        ("XoffChar", ctypes.c_char),
        ("ErrorChar", ctypes.c_char),
        ("EofChar", ctypes.c_char),
        ("EvtChar", ctypes.c_char),
        ("wReserved1", wintypes.WORD),
    ]


class CommTimeouts(ctypes.Structure):
    _fields_ = [
        ("ReadIntervalTimeout", wintypes.DWORD),
        ("ReadTotalTimeoutMultiplier", wintypes.DWORD),
        ("ReadTotalTimeoutConstant", wintypes.DWORD),
        ("WriteTotalTimeoutMultiplier", wintypes.DWORD),
        ("WriteTotalTimeoutConstant", wintypes.DWORD),
    ]


class WinSerial:
    def __init__(self, port: str, baud: int) -> None:
        if sys.platform != "win32":
            raise RuntimeError("this utility uses Windows COM ports")
        self.port = port
        self.baud = baud
        self.handle = None
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        declarations = {
            "CreateFileW": (
                wintypes.HANDLE,
                [
                    wintypes.LPCWSTR,
                    wintypes.DWORD,
                    wintypes.DWORD,
                    ctypes.c_void_p,
                    wintypes.DWORD,
                    wintypes.DWORD,
                    wintypes.HANDLE,
                ],
            ),
            "GetCommState": (wintypes.BOOL, [wintypes.HANDLE, ctypes.POINTER(DCB)]),
            "SetCommState": (wintypes.BOOL, [wintypes.HANDLE, ctypes.POINTER(DCB)]),
            "SetCommTimeouts": (
                wintypes.BOOL,
                [wintypes.HANDLE, ctypes.POINTER(CommTimeouts)],
            ),
            "PurgeComm": (wintypes.BOOL, [wintypes.HANDLE, wintypes.DWORD]),
            "CloseHandle": (wintypes.BOOL, [wintypes.HANDLE]),
            "WriteFile": (
                wintypes.BOOL,
                [
                    wintypes.HANDLE,
                    ctypes.c_void_p,
                    wintypes.DWORD,
                    ctypes.POINTER(wintypes.DWORD),
                    ctypes.c_void_p,
                ],
            ),
            "ReadFile": (
                wintypes.BOOL,
                [
                    wintypes.HANDLE,
                    ctypes.c_void_p,
                    wintypes.DWORD,
                    ctypes.POINTER(wintypes.DWORD),
                    ctypes.c_void_p,
                ],
            ),
        }
        for name, (restype, argtypes) in declarations.items():
            function = getattr(self.kernel, name)
            function.restype = restype
            function.argtypes = argtypes

    def open(self) -> None:
        name = self.port if self.port.startswith("\\\\.\\") else "\\\\.\\" + self.port
        self.handle = self.kernel.CreateFileW(name, 0xC0000000, 0, None, 3, 0, None)
        if self.handle == wintypes.HANDLE(-1).value:
            raise ctypes.WinError(ctypes.get_last_error())
        dcb = DCB()
        dcb.DCBlength = ctypes.sizeof(DCB)
        if not self.kernel.GetCommState(self.handle, ctypes.byref(dcb)):
            raise ctypes.WinError(ctypes.get_last_error())
        dcb.BaudRate = self.baud
        dcb.ByteSize = 8
        dcb.Parity = 0
        dcb.StopBits = 0
        dcb.Flags = 0x0001
        if not self.kernel.SetCommState(self.handle, ctypes.byref(dcb)):
            raise ctypes.WinError(ctypes.get_last_error())
        timeouts = CommTimeouts(50, 0, 250, 0, 250)
        if not self.kernel.SetCommTimeouts(self.handle, ctypes.byref(timeouts)):
            raise ctypes.WinError(ctypes.get_last_error())
        self.kernel.PurgeComm(self.handle, 0x000F)
        time.sleep(0.2)

    def close(self) -> None:
        if self.handle is not None:
            self.kernel.CloseHandle(self.handle)
            self.handle = None

    def write(self, text: str) -> None:
        data = (text + "\n").encode("ascii")
        written = wintypes.DWORD()
        if not self.kernel.WriteFile(
            self.handle,
            data,
            len(data),
            ctypes.byref(written),
            None,
        ):
            raise ctypes.WinError(ctypes.get_last_error())
        if written.value != len(data):
            raise RuntimeError("partial serial write")

    def read_line(self, timeout: float = 2.0) -> str:
        result = bytearray()
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            buffer = ctypes.create_string_buffer(256)
            received = wintypes.DWORD()
            if not self.kernel.ReadFile(
                self.handle,
                buffer,
                255,
                ctypes.byref(received),
                None,
            ):
                raise ctypes.WinError(ctypes.get_last_error())
            if received.value:
                result.extend(buffer.raw[:received.value])
                if b"\n" in result:
                    return result.split(b"\n", 1)[0].decode("ascii", "replace").strip()
        raise TimeoutError("node response timeout")


def exchange(serial: WinSerial, command: str, timeout: float = 2.0) -> str:
    serial.write(command)
    return serial.read_line(timeout)


def normalize_node_response(response: str, node: int) -> str:
    """Recover a valid NODE line if only the first response character was lost."""
    for line in reversed(response.replace("\r", "\n").split("\n")):
        line = line.strip()
        match = re.search(
            rf"(?:NODE|ODE)\s+{node}\s+(.+)$",
            line,
        )
        if match:
            return f"NODE {node} {match.group(1).strip()}"
    return response.strip()


def ping(serial: WinSerial, node: int) -> str:
    response = normalize_node_response(
        exchange(serial, f"{node} PING"),
        node,
    )
    expected = f"NODE {node} PONG"
    if response != expected:
        raise RuntimeError(f"node {node}: expected {expected!r}, got {response!r}")
    return response


def find_avrdude() -> tuple[Path, Path]:
    local = Path.home() / "AppData" / "Local" / "Arduino15" / "packages"
    candidates = list(local.glob("arduino/tools/avrdude/*/bin/avrdude.exe"))
    preferred = [
        candidate for candidate in candidates
        if "6.3.0-arduino18" in str(candidate)
    ]
    avrdude = preferred[0] if preferred else (candidates[0] if candidates else None)
    if avrdude is None:
        raise RuntimeError("Arduino AVR AVRDUDE was not found")
    config = avrdude.parent.parent / "etc" / "avrdude.conf"
    mega_config = (
        local
        / "megaTinyCore"
        / "hardware"
        / "megaavr"
        / "2.6.11"
        / "avrdude.conf"
    )
    if mega_config.is_file():
        config = mega_config
    if not config.is_file():
        raise RuntimeError(f"AVRDUDE configuration was not found: {config}")
    return avrdude, config


def validate_hex(path: Path) -> None:
    data = path.read_text(encoding="ascii")
    eof_seen = False
    for number, line in enumerate(data.splitlines(), 1):
        if eof_seen:
            if line:
                raise ValueError(f"data after EOF at line {number}")
            continue
        if not line.startswith(":"):
            raise ValueError(f"invalid Intel HEX line {number}")
        record = bytes.fromhex(line[1:])
        if len(record) < 5 or len(record) != record[0] + 5 or sum(record) & 0xFF:
            raise ValueError(f"invalid Intel HEX checksum or length at line {number}")
        if record[3] == 1:
            eof_seen = True
    if not eof_seen:
        raise ValueError("Intel HEX EOF record missing")


def upload(port: str, node: int, hex_path: Path) -> None:
    hex_path = hex_path.resolve()
    validate_hex(hex_path)
    serial = WinSerial(port, 2400)
    try:
        serial.open()
        ping(serial, node)
        response = normalize_node_response(
            exchange(serial, f"{node} BOOT", timeout=2.0),
            node,
        )
        expected = f"NODE {node} BOOT READY"
        if response != expected:
            raise RuntimeError(f"expected {expected!r}, got {response!r}")
    finally:
        serial.close()

    print("Addressed boot request accepted; waiting 750 ms for software reset.")
    time.sleep(0.75)

    avrdude, config = find_avrdude()
    digest = hashlib.sha256(hex_path.read_bytes()).hexdigest()
    print(f"Application SHA-256: {digest}")
    args = [
        str(avrdude),
        "-C",
        str(config),
        "-v",
        "-p",
        "t1614",
        "-c",
        "arduino",
        "-P",
        port,
        "-b",
        "115200",
        "-D",
        "-U",
        f"flash:w:{hex_path}:i",
        "-U",
        f"flash:v:{hex_path}:i",
    ]
    import subprocess

    subprocess.run(args, check=True)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument(
        "--unsafe-experimental",
        action="store_true",
        help="acknowledge that this address-selection POC is experimental",
    )
    sub = parser.add_subparsers(dest="action", required=True)
    for name in ("ping", "status", "boot"):
        command = sub.add_parser(name)
        command.add_argument("node", type=int, choices=range(1, 8))
    blink_parser = sub.add_parser("blink")
    blink_parser.add_argument("node", type=int, choices=range(1, 8))
    blink_parser.add_argument("milliseconds", type=int)
    command_parser = sub.add_parser("command")
    command_parser.add_argument("node", type=int, choices=range(1, 8))
    command_parser.add_argument("arguments", nargs=argparse.REMAINDER)
    upload_parser = sub.add_parser("upload")
    upload_parser.add_argument("node", type=int, choices=range(1, 8))
    upload_parser.add_argument("hex", type=Path)
    args = parser.parse_args()
    if not args.unsafe_experimental:
        parser.error("pass --unsafe-experimental to acknowledge hardware mode")
    try:
        if args.action in ("ping", "status", "boot", "blink", "command"):
            serial = WinSerial(args.port, 2400)
            serial.open()
            try:
                if args.action == "ping":
                    print(ping(serial, args.node))
                elif args.action == "status":
                    print(normalize_node_response(
                        exchange(serial, f"{args.node} STATUS"),
                        args.node,
                    ))
                elif args.action == "command":
                    if not args.arguments:
                        raise ValueError("command arguments are required")
                    print(normalize_node_response(
                        exchange(serial, f"{args.node} {' '.join(args.arguments)}"),
                        args.node,
                    ))
                elif args.action == "blink":
                    if not 50 <= args.milliseconds <= 60000:
                        raise ValueError("blink interval must be 50-60000 ms")
                    print(normalize_node_response(
                        exchange(
                            serial,
                            f"{args.node} BLINK {args.milliseconds}",
                        ),
                        args.node,
                    ))
                else:
                    response = normalize_node_response(
                        exchange(serial, f"{args.node} BOOT", timeout=2.0),
                        args.node,
                    )
                    expected = f"NODE {args.node} BOOT READY"
                    if response != expected:
                        raise RuntimeError(
                            f"expected {expected!r}, got {response!r}"
                        )
                    print(response)
            finally:
                serial.close()
        else:
            upload(args.port, args.node, args.hex)
    except (OSError, RuntimeError, TimeoutError, ValueError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
