"""Interactive serial console for the ESP-01S LED command firmware."""

import argparse
import math
import sys
import time

try:
    import serial
except ImportError:
    print(
        "pyserial is required. Install it with: py -m pip install pyserial",
        file=sys.stderr,
    )
    raise SystemExit(1)


MIN_BLINK_HZ = 0.1
MAX_BLINK_HZ = 20.0


def normalize_command(text: str) -> str:
    parts = text.strip().split()
    if not parts:
        raise ValueError("Enter ON, OFF, BLINK <Hz>, HELP, or EXIT.")

    command = parts[0].upper()
    if command in ("EXIT", "QUIT"):
        if len(parts) != 1:
            raise ValueError("EXIT does not take arguments.")
        return "EXIT"
    if command == "HELP":
        if len(parts) != 1:
            raise ValueError("HELP does not take arguments.")
        return "HELP"
    if command in ("ON", "OFF"):
        if len(parts) != 1:
            raise ValueError(f"{command} does not take arguments.")
        return command
    if command != "BLINK" or len(parts) != 2:
        raise ValueError("Use ON, OFF, BLINK <Hz>, HELP, or EXIT.")

    try:
        frequency = float(parts[1])
    except ValueError as exc:
        raise ValueError("BLINK frequency must be a number from 0.1 to 20 Hz.") from exc

    if not math.isfinite(frequency) or not MIN_BLINK_HZ <= frequency <= MAX_BLINK_HZ:
        raise ValueError("BLINK frequency must be from 0.1 to 20 Hz.")

    return f"BLINK {frequency:g}"


def read_response(port: serial.Serial) -> bool:
    deadline = time.monotonic() + 1.5
    got_status = False

    while time.monotonic() < deadline:
        raw_line = port.readline()
        if not raw_line:
            continue

        message = raw_line.decode("utf-8", errors="replace").strip()
        if not message:
            continue

        print(f"ESP: {message}")
        if (
            message.startswith("OK ")
            or message.startswith("ERR ")
            or message == "QUEUED"
        ):
            got_status = True
            break

    return got_status


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Send LED commands to the ESP-01S over a USB-to-TTL serial port."
    )
    parser.add_argument("--port", default="COM5", help="serial port (default: COM5)")
    parser.add_argument(
        "--baud", type=int, default=115200, help="baud rate (default: 115200)"
    )
    args = parser.parse_args()

    port = serial.Serial(
        port=None,
        baudrate=args.baud,
        timeout=0.1,
        write_timeout=1,
    )
    port.port = args.port
    port.dtr = False
    port.rts = False

    try:
        port.open()
    except serial.SerialException as exc:
        print(f"Could not open {args.port}: {exc}", file=sys.stderr)
        return 1

    try:
        port.reset_input_buffer()
        print(f"Connected to {args.port} at {args.baud} baud.")
        print("Commands: ON, OFF, BLINK <Hz> (0.1-20), HELP, EXIT")

        while True:
            try:
                text = input("> ")
            except EOFError:
                print()
                break

            try:
                command = normalize_command(text)
            except ValueError as exc:
                print(f"Error: {exc}")
                continue

            if command == "EXIT":
                break
            if command == "HELP":
                print("ON: LED on | OFF: LED off | BLINK <Hz>: set cycles per second")
                continue

            try:
                port.write((command + "\n").encode("ascii"))
                port.flush()
            except serial.SerialException as exc:
                print(f"Serial write failed: {exc}", file=sys.stderr)
                return 1

            if not read_response(port):
                print(
                    "No command reply. Check that the ESP is in normal boot mode "
                    "and running the serial-command firmware."
                )
    except serial.SerialException as exc:
        print(f"Serial communication failed: {exc}", file=sys.stderr)
        return 1
    finally:
        port.close()

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
