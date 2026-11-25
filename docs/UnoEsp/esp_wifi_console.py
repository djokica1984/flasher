"""Interactive Wi-Fi console for the ESP-01S LED command firmware."""

import argparse
import math
import os
import sys
from pathlib import Path
from urllib.error import HTTPError, URLError
from urllib.parse import urlencode
from urllib.request import Request, urlopen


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


def send_command(host: str, token: str, command: str, timeout: float) -> str:
    body = urlencode({"command": command}).encode("ascii")
    request = Request(
        f"http://{host}/command",
        data=body,
        headers={
            "Content-Type": "application/x-www-form-urlencoded",
            "X-Command-Token": token,
        },
        method="POST",
    )
    with urlopen(request, timeout=timeout) as response:
        return response.read().decode("utf-8", errors="replace").strip()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Send LED commands to an ESP-01S over your local Wi-Fi network."
    )
    parser.add_argument("--host", required=True, help="ESP IP address or hostname")
    token_source = parser.add_mutually_exclusive_group()
    token_source.add_argument(
        "--token",
        help="command token (or set ESP_COMMAND_TOKEN environment variable)",
    )
    token_source.add_argument(
        "--token-file",
        type=Path,
        help="read the command token from a local text file",
    )
    parser.add_argument(
        "--timeout", type=float, default=3.0, help="request timeout in seconds"
    )
    args = parser.parse_args()

    token = args.token or os.environ.get("ESP_COMMAND_TOKEN")
    if args.token_file:
        try:
            token = args.token_file.read_text(encoding="utf-8").strip()
        except OSError as exc:
            parser.error(f"could not read --token-file: {exc}")
    if not token:
        parser.error("provide --token or set ESP_COMMAND_TOKEN")
    if args.timeout <= 0 or "/" in args.host or "://" in args.host:
        parser.error(
            "--host must be a hostname/IP without a scheme or path, "
            "and timeout must be positive"
        )

    print(f"ESP target: {args.host} over Wi-Fi.")
    print("Commands: ON, OFF, BLINK <Hz> (0.1-20), HELP, EXIT")

    while True:
        try:
            text = input("> ")
        except EOFError:
            print()
            return 0

        try:
            command = normalize_command(text)
        except ValueError as exc:
            print(f"Error: {exc}")
            continue

        if command == "EXIT":
            return 0
        if command == "HELP":
            print("ON: LED on | OFF: LED off | BLINK <Hz>: set cycles per second")
            continue

        try:
            print(f"ESP: {send_command(args.host, token, command, args.timeout)}")
        except HTTPError as exc:
            message = exc.read().decode("utf-8", errors="replace").strip()
            print(f"ESP HTTP {exc.code}: {message}", file=sys.stderr)
        except (URLError, TimeoutError, OSError) as exc:
            print(f"Network request failed: {exc}", file=sys.stderr)


if __name__ == "__main__":
    raise SystemExit(main())
