#!/usr/bin/env python3
"""Windows COM-port proof of concept for two addressable ATtiny1614 nodes."""

from __future__ import annotations

import argparse
import binascii
import ctypes
import hashlib
import json
import re
import subprocess
import sys
import time
import zlib
from ctypes import wintypes
from pathlib import Path


APP_START = 0x1000
APP_END = 0x4000
PAGE = 64
CHUNK = 16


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
            raise RuntimeError("this POC supports Windows COM ports only")
        self.port = port
        self.baud = baud
        self.handle = None
        self.kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        self.kernel.CreateFileW.restype = wintypes.HANDLE
        self.kernel.CreateFileW.argtypes = [
            wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, ctypes.c_void_p,
            wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE,
        ]
        self.kernel.GetCommState.restype = wintypes.BOOL
        self.kernel.GetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
        self.kernel.SetCommState.restype = wintypes.BOOL
        self.kernel.SetCommState.argtypes = [wintypes.HANDLE, ctypes.POINTER(DCB)]
        self.kernel.SetCommTimeouts.restype = wintypes.BOOL
        self.kernel.SetCommTimeouts.argtypes = [wintypes.HANDLE, ctypes.POINTER(CommTimeouts)]
        self.kernel.PurgeComm.restype = wintypes.BOOL
        self.kernel.PurgeComm.argtypes = [wintypes.HANDLE, wintypes.DWORD]
        self.kernel.CloseHandle.restype = wintypes.BOOL
        self.kernel.CloseHandle.argtypes = [wintypes.HANDLE]
        self.kernel.WriteFile.restype = wintypes.BOOL
        self.kernel.WriteFile.argtypes = [
            wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
            ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
        ]
        self.kernel.ReadFile.restype = wintypes.BOOL
        self.kernel.ReadFile.argtypes = [
            wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD,
            ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
        ]

    def open(self) -> None:
        name = self.port if self.port.startswith("\\\\.\\") else "\\\\.\\" + self.port
        self.handle = self.kernel.CreateFileW(name, 0xc0000000, 0, None, 3, 0, None)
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
        self.kernel.PurgeComm(self.handle, 0x000f)
        time.sleep(0.2)

    def close(self) -> None:
        if self.handle is not None:
            self.kernel.CloseHandle(self.handle)
            self.handle = None

    def write(self, text: str) -> None:
        data = (text + "\n").encode("ascii")
        written = wintypes.DWORD()
        if not self.kernel.WriteFile(self.handle, data, len(data), ctypes.byref(written), None):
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
                self.handle, buffer, 255, ctypes.byref(received), None
            ):
                raise ctypes.WinError(ctypes.get_last_error())
            if received.value:
                result.extend(buffer.raw[:received.value])
                if b"\n" in result:
                    raw = result.split(b"\n", 1)[0]
                    try:
                        return raw.decode("ascii").strip()
                    except UnicodeDecodeError as exc:
                        raise RuntimeError(
                            f"malformed non-ASCII UART line: {raw.hex(' ')}"
                        ) from exc
        raise TimeoutError("node response timeout")

    def set_baud_and_read(self, baud: int, command: str, timeout: float = 0.5) -> bytes:
        dcb = DCB()
        dcb.DCBlength = ctypes.sizeof(DCB)
        if not self.kernel.GetCommState(self.handle, ctypes.byref(dcb)):
            raise ctypes.WinError(ctypes.get_last_error())
        dcb.BaudRate = baud
        dcb.ByteSize = 8
        dcb.Parity = 0
        dcb.StopBits = 0
        dcb.Flags = 0x0001
        if not self.kernel.SetCommState(self.handle, ctypes.byref(dcb)):
            raise ctypes.WinError(ctypes.get_last_error())
        time.sleep(0.05)
        self.kernel.PurgeComm(self.handle, 0x000f)
        self.write(command)
        result = bytearray()
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            buffer = ctypes.create_string_buffer(256)
            received = wintypes.DWORD()
            if not self.kernel.ReadFile(
                self.handle, buffer, 255, ctypes.byref(received), None
            ):
                raise ctypes.WinError(ctypes.get_last_error())
            if received.value:
                result.extend(buffer.raw[:received.value])
        return bytes(result)


def load_hex(path: Path) -> bytes:
    data = {}
    base = 0
    eof = False
    for number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if eof or not re.fullmatch(r":[0-9A-Fa-f]+", line):
            raise ValueError(f"line {number}: unexpected record")
        record = bytes.fromhex(line[1:])
        if len(record) < 5 or len(record) != record[0] + 5 or sum(record) & 0xff:
            raise ValueError(f"line {number}: invalid length or checksum")
        count = record[0]
        address = (record[1] << 8) | record[2]
        kind = record[3]
        payload = record[4:-1]
        if kind == 0:
            for offset, value in enumerate(payload):
                position = base + address + offset
                if not APP_START <= position < APP_END or position in data:
                    raise ValueError(f"line {number}: overlapping or out-of-range data")
                data[position] = value
        elif kind == 1 and count == 0 and address == 0:
            eof = True
        elif kind in (2, 4) and count == 2 and address == 0:
            base = int.from_bytes(payload, "big") << (4 if kind == 2 else 16)
        else:
            raise ValueError(f"line {number}: unsupported record")
    if not eof or APP_START not in data:
        raise ValueError("missing EOF or application reset vector")
    length = ((max(data) - APP_START + 1 + PAGE - 1) // PAGE) * PAGE
    return bytes(data.get(APP_START + i, 0xff) for i in range(length))


def check_manifest(directory: Path, node: int) -> bytes:
    manifest_path = directory / "manifest.json"
    image_path = directory / "application.hex"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    if manifest.get("node") != node or manifest.get("mcu") != "attiny1614":
        raise ValueError("manifest does not match the requested node")
    if hashlib.sha256(image_path.read_bytes()).hexdigest() != manifest.get("application_sha256"):
        raise ValueError("application HEX does not match its manifest")
    return load_hex(image_path)


def exchange(serial: WinSerial, command: str, timeout: float = 2.0) -> str:
    serial.write(command)
    return serial.read_line(timeout)


def frame(serial: WinSerial, node: int, prefix: str) -> str:
    request = f"B{node} {prefix}"
    crc = binascii.crc_hqx(request.encode("ascii"), 0xffff)
    response = exchange(serial, f"{request} {crc:04X}")
    match = re.fullmatch(r"(.+) ([0-9A-F]{4})", response)
    if not match:
        raise RuntimeError(f"invalid bootloader response: {response}")
    payload = match.group(1)
    if binascii.crc_hqx(payload.encode("ascii"), 0xffff) != int(match.group(2), 16):
        raise RuntimeError("bootloader response CRC mismatch")
    return payload


def ping(serial: WinSerial, node: int) -> str:
    response = exchange(serial, f"{node} PING")
    if response != f"NODE {node} PONG":
        raise RuntimeError(f"node {node}: unexpected PING response: {response}")
    return response


def boot_and_upload(serial: WinSerial, node: int, image: bytes) -> None:
    try:
        response = exchange(serial, f"{node} BOOT", 1.0)
        if response != f"NODE {node} BOOT READY":
            raise RuntimeError(f"unexpected boot-entry response: {response}")
    except TimeoutError:
        raise RuntimeError("application did not accept the BOOT request")

    time.sleep(0.3)
    identity = frame(serial, node, "I")
    if identity not in (f"B{node} OK I V", f"B{node} OK I I"):
        raise RuntimeError(f"unexpected bootloader identity: {identity}")

    crc = zlib.crc32(image)
    if frame(serial, node, f"B {len(image):04X} {crc:08X}") != f"B{node} OK B":
        raise RuntimeError("begin rejected")
    for offset in range(0, len(image), CHUNK):
        chunk = image[offset:offset + CHUNK]
        response = frame(serial, node, f"W {offset:04X} {chunk.hex().upper()}")
        expected = f"B{node} OK W {offset + CHUNK:04X}"
        if response != expected:
            raise RuntimeError(f"write rejected at {offset:04X}: {response}")
        print(f"node {node}: {offset + CHUNK}/{len(image)} bytes")
    if frame(serial, node, "C") != f"B{node} OK C":
        raise RuntimeError("commit or verification rejected")
    print(f"node {node}: upload committed and restart requested")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--build", type=Path)
    parser.add_argument("--unsafe-experimental", action="store_true")
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("ping")
    sub.add_parser("status")
    sub.add_parser("identity")
    sub.add_parser("probe")
    sub.add_parser("raw")
    sub.add_parser("upload")
    upload = sub.choices["upload"]
    upload.add_argument("--node", type=int, choices=(1, 2), required=True)
    args = parser.parse_args()
    if not args.unsafe_experimental:
        parser.error("this POC is hardware-experimental; pass --unsafe-experimental")

    serial = WinSerial(args.port, args.baud)
    try:
        serial.open()
        if args.action == "ping":
            print(ping(serial, 1))
            print(ping(serial, 2))
        elif args.action == "status":
            print(exchange(serial, "1 STATUS"))
            print(exchange(serial, "2 STATUS"))
        elif args.action == "identity":
            print(frame(serial, 1, "I"))
        elif args.action == "raw":
            serial.write("1 PING")
            time.sleep(1.0)
            print(serial.set_baud_and_read(args.baud, "", timeout=1.0).hex(" "))
        elif args.action == "probe":
            identity_crc = binascii.crc_hqx(b"B1 I", 0xffff)
            ping_text = "1 PING"
            identity_text = f"B1 I {identity_crc:04X}"
            for baud in (9600, 19200, 38400, 57600, 115200):
                print(f"baud {baud}: ping={serial.set_baud_and_read(baud, ping_text).hex(' ')}",
                      flush=True)
                print(f"baud {baud}: identity={serial.set_baud_and_read(baud, identity_text).hex(' ')}",
                      flush=True)
        else:
            if args.build is None:
                parser.error("--build is required for upload")
            directory = args.build / f"node-{args.node}"
            image = check_manifest(directory, args.node)
            boot_and_upload(serial, args.node, image)
    except (OSError, RuntimeError, TimeoutError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1
    finally:
        serial.close()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
