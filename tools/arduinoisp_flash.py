#!/usr/bin/env python3
"""Program classic AVR flash through an ArduinoISP serial programmer on Windows."""

from __future__ import annotations

import argparse
import ctypes
import hashlib
import sys
import time
from ctypes import wintypes
from pathlib import Path

STK_INSYNC = 0x14
STK_OK = 0x10
STK_EOP = 0x20
MAX_FLASH_SIZE = 0x20000
SUPPORTED_PAGE_SIZES = (32, 64, 128, 256)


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


class Win32Serial:
    """Use the COM port's existing DCB settings; do not call SetCommState."""

    def __init__(self, port: str, baud: int) -> None:
        if sys.platform != "win32":
            raise RuntimeError("This uploader currently supports Windows only.")
        self.port = port
        self.baud = baud
        self.handle: wintypes.HANDLE | None = None
        self.kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        self._declare_api()

    def _declare_api(self) -> None:
        kernel = self.kernel32
        kernel.CreateFileW.restype = wintypes.HANDLE
        kernel.CreateFileW.argtypes = [
            wintypes.LPCWSTR,
            wintypes.DWORD,
            wintypes.DWORD,
            ctypes.c_void_p,
            wintypes.DWORD,
            wintypes.DWORD,
            wintypes.HANDLE,
        ]
        declarations = {
            "GetCommState": [wintypes.HANDLE, ctypes.POINTER(DCB)],
            "SetCommTimeouts": [wintypes.HANDLE, ctypes.POINTER(CommTimeouts)],
            "PurgeComm": [wintypes.HANDLE, wintypes.DWORD],
            "WriteFile": [
                wintypes.HANDLE,
                ctypes.c_void_p,
                wintypes.DWORD,
                ctypes.POINTER(wintypes.DWORD),
                ctypes.c_void_p,
            ],
            "ReadFile": [
                wintypes.HANDLE,
                ctypes.c_void_p,
                wintypes.DWORD,
                ctypes.POINTER(wintypes.DWORD),
                ctypes.c_void_p,
            ],
            "CloseHandle": [wintypes.HANDLE],
        }
        for name, arguments in declarations.items():
            function = getattr(kernel, name)
            function.argtypes = arguments
            function.restype = wintypes.BOOL

    def open(self) -> None:
        device_name = self.port
        if not device_name.startswith("\\\\.\\"):
            device_name = "\\\\.\\" + device_name

        self.handle = self.kernel32.CreateFileW(
            device_name,
            0xC0000000,
            0,
            None,
            3,
            0,
            None,
        )
        if self.handle == wintypes.HANDLE(-1).value:
            self.handle = None
            raise ctypes.WinError(ctypes.get_last_error())

        dcb = DCB()
        dcb.DCBlength = ctypes.sizeof(DCB)
        if not self.kernel32.GetCommState(self.handle, ctypes.byref(dcb)):
            raise ctypes.WinError(ctypes.get_last_error())
        settings = (dcb.BaudRate, dcb.ByteSize, dcb.Parity, dcb.StopBits)
        if settings != (self.baud, 8, 0, 0):
            stop_bits = {0: "1", 1: "1.5", 2: "2"}.get(
                dcb.StopBits, str(dcb.StopBits)
            )
            raise RuntimeError(
                f"{self.port} is configured as {settings[0]} baud, "
                f"{settings[1]} data bits, parity {settings[2]}, "
                f"{stop_bits} stop bits; expected {self.baud} 8N1. "
                "Set the port speed in Arduino IDE Serial Monitor, close the "
                "monitor, and retry. This uploader deliberately avoids "
                "SetCommState because it fails with some Windows USB-serial drivers."
            )

        timeouts = CommTimeouts(0xFFFFFFFF, 0, 10000, 0, 10000)
        if not self.kernel32.SetCommTimeouts(
            self.handle, ctypes.byref(timeouts)
        ):
            raise ctypes.WinError(ctypes.get_last_error())
        if not self.kernel32.PurgeComm(self.handle, 0x000F):
            raise ctypes.WinError(ctypes.get_last_error())
        time.sleep(2.5)

    def close(self) -> None:
        if self.handle is not None:
            self.kernel32.CloseHandle(self.handle)
            self.handle = None

    def write(self, data: bytes) -> None:
        if self.handle is None:
            raise RuntimeError("Serial port is not open.")
        buffer = ctypes.create_string_buffer(data)
        written = wintypes.DWORD()
        if not self.kernel32.WriteFile(
            self.handle, buffer, len(data), ctypes.byref(written), None
        ):
            raise ctypes.WinError(ctypes.get_last_error())
        if written.value != len(data):
            raise OSError(f"Partial serial write: {written.value}/{len(data)} bytes.")

    def read_exact(self, size: int, timeout: float = 12.0) -> bytes:
        if self.handle is None:
            raise RuntimeError("Serial port is not open.")
        result = bytearray()
        deadline = time.monotonic() + timeout
        while len(result) < size and time.monotonic() < deadline:
            buffer = ctypes.create_string_buffer(size - len(result))
            received = wintypes.DWORD()
            if not self.kernel32.ReadFile(
                self.handle,
                buffer,
                size - len(result),
                ctypes.byref(received),
                None,
            ):
                raise ctypes.WinError(ctypes.get_last_error())
            if received.value:
                result.extend(buffer.raw[: received.value])
        if len(result) != size:
            raise TimeoutError(
                f"Timed out waiting for {size} bytes; received {result.hex(' ')}."
            )
        return bytes(result)


def parse_hex_file(path: Path, flash_size: int) -> dict[int, int]:
    memory: dict[int, int] = {}
    upper_address = 0
    eof_seen = False

    for line_number, line in enumerate(path.read_text(encoding="ascii").splitlines(), 1):
        if eof_seen:
            if line.strip():
                raise ValueError(f"Unexpected data after EOF at line {line_number}.")
            continue
        if not line.startswith(":"):
            raise ValueError(f"Invalid Intel HEX record at line {line_number}.")

        try:
            record = bytes.fromhex(line[1:])
        except ValueError as exc:
            raise ValueError(f"Invalid Intel HEX data at line {line_number}.") from exc
        if len(record) < 5:
            raise ValueError(f"Short Intel HEX record at line {line_number}.")

        count = record[0]
        if len(record) != count + 5 or sum(record) & 0xFF:
            raise ValueError(f"Invalid length or checksum at line {line_number}.")

        address = (record[1] << 8) | record[2]
        record_type = record[3]
        data = record[4 : 4 + count]

        if record_type == 0:
            for offset, value in enumerate(data):
                absolute_address = upper_address + address + offset
                if absolute_address >= flash_size:
                    raise ValueError(
                        f"HEX address 0x{absolute_address:X} exceeds "
                        f"flash size 0x{flash_size:X}."
                    )
                previous = memory.get(absolute_address)
                if previous is not None and previous != value:
                    raise ValueError(
                        f"Conflicting HEX data at 0x{absolute_address:X}."
                    )
                memory[absolute_address] = value
        elif record_type == 1:
            if count or address:
                raise ValueError(f"Invalid EOF record at line {line_number}.")
            eof_seen = True
        elif record_type == 2:
            if count != 2:
                raise ValueError(
                    f"Invalid extended segment address at line {line_number}."
                )
            upper_address = int.from_bytes(data, "big") << 4
        elif record_type == 4:
            if count != 2:
                raise ValueError(
                    f"Invalid extended linear address at line {line_number}."
                )
            upper_address = int.from_bytes(data, "big") << 16
        elif record_type not in (3, 5):
            raise ValueError(
                f"Unsupported Intel HEX record type {record_type} at line {line_number}."
            )

    if not eof_seen:
        raise ValueError("Intel HEX file has no EOF record.")
    if not memory:
        raise ValueError("Intel HEX file contains no flash data.")
    return memory


def parse_signature(value: str) -> bytes:
    normalized = value.removeprefix("0x").replace(" ", "")
    try:
        signature = bytes.fromhex(normalized)
    except ValueError as exc:
        raise ValueError("Signature must be six hex digits, e.g. 1E950F.") from exc
    if len(signature) != 3:
        raise ValueError("Signature must be six hex digits, e.g. 1E950F.")
    return signature


def expect_ok(serial: Win32Serial, command_name: str) -> None:
    response = serial.read_exact(2)
    if response != bytes((STK_INSYNC, STK_OK)):
        raise RuntimeError(
            f"{command_name} returned {response.hex(' ').upper()}, "
            f"expected 14 10."
        )


def enter_programming_mode(serial: Win32Serial) -> None:
    serial.write(bytes((ord("0"), STK_EOP)))
    expect_ok(serial, "STK500 sync")
    serial.write(bytes((ord("P"), STK_EOP)))
    expect_ok(serial, "Enter programming mode")


def read_signature(serial: Win32Serial) -> bytes:
    serial.write(bytes((0x75, STK_EOP)))
    response = serial.read_exact(5)
    if response[0] != STK_INSYNC or response[-1] != STK_OK:
        raise RuntimeError(
            f"Invalid signature response: {response.hex(' ').upper()}."
        )
    return response[1:4]


def leave_programming_mode(serial: Win32Serial) -> None:
    serial.write(bytes((ord("Q"), STK_EOP)))
    expect_ok(serial, "Leave programming mode")


def load_address(serial: Win32Serial, byte_address: int) -> None:
    if byte_address & 1:
        raise ValueError("AVR flash address must be word-aligned.")
    word_address = byte_address // 2
    serial.write(
        bytes(
            (
                0x55,
                word_address & 0xFF,
                (word_address >> 8) & 0xFF,
                STK_EOP,
            )
        )
    )
    expect_ok(serial, "Load flash address")


def read_page(serial: Win32Serial, byte_address: int, page_size: int) -> bytes:
    load_address(serial, byte_address)
    serial.write(
        bytes((0x74, page_size >> 8, page_size & 0xFF, ord("F"), STK_EOP))
    )
    response = serial.read_exact(page_size + 2)
    if response[0] != STK_INSYNC or response[-1] != STK_OK:
        raise RuntimeError(
            f"Invalid flash read response at 0x{byte_address:04X}."
        )
    return response[1:-1]


def configure_arduino_isp(
    serial: Win32Serial, page_size: int, eeprom_size: int, flash_size: int
) -> None:
    parameters = bytearray(20)
    parameters[12:14] = page_size.to_bytes(2, "big")
    parameters[14:16] = eeprom_size.to_bytes(2, "big")
    parameters[16:20] = flash_size.to_bytes(4, "big")
    serial.write(bytes((ord("B"),)) + parameters + bytes((STK_EOP,)))
    expect_ok(serial, "Set ArduinoISP device parameters")


def identify(port_name: str, baud: int) -> int:
    serial = Win32Serial(port_name, baud)
    try:
        serial.open()
        enter_programming_mode(serial)
        signature = read_signature(serial)
        leave_programming_mode(serial)
        print(f"Programmer on {port_name}: target signature {signature.hex().upper()}")
        return 0
    finally:
        serial.close()


def confirm_erase(yes: bool) -> bool:
    print(
        "WARNING: chip erase clears the target's bootloader. "
        "EEPROM may also be erased depending on its EESAVE fuse."
    )
    if yes:
        return True
    if not sys.stdin.isatty():
        raise RuntimeError(
            "Interactive confirmation is unavailable; pass --yes to explicitly "
            "allow chip erase."
        )
    return input("Type ERASE to continue: ").strip() == "ERASE"


def flash_image(args: argparse.Namespace, memory: dict[int, int]) -> int:
    expected_signature = parse_signature(args.signature)
    serial = Win32Serial(args.port, args.baud)
    try:
        serial.open()
        enter_programming_mode(serial)
        actual_signature = read_signature(serial)
        if actual_signature != expected_signature:
            raise RuntimeError(
                f"Target signature is {actual_signature.hex().upper()}, "
                f"not the requested {expected_signature.hex().upper()}; "
                "refusing to erase."
            )
        print(f"Target confirmed: signature {actual_signature.hex().upper()}.")

        configure_arduino_isp(
            serial, args.page_size, args.eeprom_size, args.flash_size
        )
        if not confirm_erase(args.yes):
            leave_programming_mode(serial)
            print("Cancelled; target flash was not erased.")
            return 0

        serial.write(bytes((0x56, 0xAC, 0x80, 0x00, 0x00, STK_EOP)))
        erase_response = serial.read_exact(3)
        if erase_response[0] != STK_INSYNC or erase_response[2] != STK_OK:
            raise RuntimeError(
                "ArduinoISP universal chip-erase command failed: "
                f"{erase_response.hex(' ').upper()}."
            )
        print("Chip erase completed.")
        time.sleep(0.1)

        page_count = (max(memory) // args.page_size) + 1
        for page_index in range(page_count):
            address = page_index * args.page_size
            expected = bytes(
                memory.get(address + offset, 0xFF)
                for offset in range(args.page_size)
            )
            if any(value != 0xFF for value in expected):
                load_address(serial, address)
                packet = (
                    bytes((0x64, args.page_size >> 8, args.page_size & 0xFF, ord("F")))
                    + expected
                    + bytes((STK_EOP,))
                )
                serial.write(packet)
                expect_ok(serial, f"Program page at 0x{address:04X}")

            actual = read_page(serial, address, args.page_size)
            if actual != expected:
                mismatch = next(
                    index
                    for index, (written, read) in enumerate(zip(expected, actual))
                    if written != read
                )
                raise RuntimeError(
                    f"Verification failed at 0x{address + mismatch:04X}: "
                    f"expected {expected[mismatch]:02X}, got {actual[mismatch]:02X}."
                )
            print(f"Verified page {page_index + 1}/{page_count}.")

        leave_programming_mode(serial)
        print(
            f"SUCCESS: {len(memory)} HEX bytes programmed and verified; "
            f"SHA-256 {hashlib.sha256(args.hex.read_bytes()).hexdigest().upper()}."
        )
        return 0
    finally:
        serial.close()


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Identify or flash an AVR target through ArduinoISP on Windows."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)

    identify_parser = subparsers.add_parser(
        "identify", help="read and print the target's AVR signature (no flash write)"
    )
    identify_parser.add_argument("--port", required=True, help="programmer COM port")
    identify_parser.add_argument("--baud", type=int, default=19200)

    flash_parser = subparsers.add_parser(
        "flash", help="chip-erase, program, and verify an Intel HEX image"
    )
    flash_parser.add_argument("--hex", type=Path, required=True, help="Intel HEX file")
    flash_parser.add_argument("--port", required=True, help="programmer COM port")
    flash_parser.add_argument("--baud", type=int, default=19200)
    flash_parser.add_argument(
        "--signature", required=True, help="expected 3-byte AVR signature, e.g. 1E950F"
    )
    flash_parser.add_argument(
        "--flash-size", type=int, required=True, help="target flash size in bytes"
    )
    flash_parser.add_argument(
        "--page-size", type=int, required=True, help="target flash page size in bytes"
    )
    flash_parser.add_argument(
        "--eeprom-size", type=int, default=1024, help="EEPROM size in bytes (default: 1024)"
    )
    flash_parser.add_argument(
        "--dry-run", action="store_true", help="validate the HEX and options without opening COM"
    )
    flash_parser.add_argument(
        "--yes", action="store_true", help="skip the interactive chip-erase confirmation"
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "identify":
            if args.baud <= 0:
                raise ValueError("Baud rate must be positive.")
            return identify(args.port, args.baud)

        signature = parse_signature(args.signature)
        if args.baud <= 0:
            raise ValueError("Baud rate must be positive.")
        if args.flash_size <= 0 or args.flash_size > MAX_FLASH_SIZE:
            raise ValueError(
                f"Flash size must be 1..{MAX_FLASH_SIZE} bytes; classic "
                "ArduinoISP uses 16-bit word addresses."
            )
        if args.page_size not in SUPPORTED_PAGE_SIZES:
            raise ValueError(
                f"Page size must be one of {SUPPORTED_PAGE_SIZES} bytes."
            )
        if args.page_size > args.flash_size:
            raise ValueError("Page size cannot exceed flash size.")
        if args.flash_size % args.page_size:
            raise ValueError("Flash size must be a multiple of the page size.")
        if not 0 <= args.eeprom_size <= 0xFFFF:
            raise ValueError("EEPROM size must fit in an unsigned 16-bit value.")
        if not args.hex.is_file():
            raise ValueError(f"HEX file not found: {args.hex}")

        memory = parse_hex_file(args.hex, args.flash_size)
        print(
            f"Validated {len(memory)} flash bytes through "
            f"0x{max(memory):04X}; target signature {signature.hex().upper()}, "
            f"{args.flash_size} bytes flash, {args.page_size}-byte pages."
        )
        if args.dry_run:
            print("Dry run only; COM was not opened and no flash was changed.")
            return 0
        return flash_image(args, memory)
    except (OSError, RuntimeError, TimeoutError, ValueError) as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
