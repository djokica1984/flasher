#!/usr/bin/env python3
"""Send one pair-level command to an ESP-01S actuator node over MQTT/TLS."""

from __future__ import annotations

import argparse
import os
import re
import secrets
import sys
import threading
from pathlib import Path


def parse_args(argv: list[str] | None = None) -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default=os.environ.get("ANDRUINO_MQTT_HOST"))
    parser.add_argument("--port", type=int, default=8883)
    parser.add_argument(
        "--device-id",
        default=os.environ.get("ANDRUINO_MQTT_DEVICE_ID", "actuator-node-1"),
    )
    parser.add_argument("--username", default=os.environ.get("ANDRUINO_MQTT_USERNAME"))
    parser.add_argument("--password", default=os.environ.get("ANDRUINO_MQTT_PASSWORD"))
    parser.add_argument(
        "--ca-file",
        default=os.environ.get("ANDRUINO_MQTT_CA_FILE"),
        help="trusted broker root certificate PEM file",
    )
    parser.add_argument("--timeout", type=float, default=10.0)
    parser.add_argument("--command", required=True, help='e.g. "STATUS 1" or "MOVE 1 FORWARD 80"')
    args = parser.parse_args(argv)
    if not args.host:
        parser.error("--host or ANDRUINO_MQTT_HOST is required")
    if not args.ca_file:
        parser.error("--ca-file or ANDRUINO_MQTT_CA_FILE is required")
    if not Path(args.ca_file).is_file():
        parser.error(f"CA certificate file does not exist: {args.ca_file}")
    if not re.fullmatch(r"[A-Za-z0-9._-]{1,48}", args.device_id):
        parser.error("--device-id may contain only letters, digits, dot, underscore, and hyphen")
    if not 1 <= args.port <= 65535:
        parser.error("--port must be between 1 and 65535")
    if args.timeout <= 0:
        parser.error("--timeout must be positive")
    command = args.command.strip().upper()
    if not command or len(command) >= 96 or any(char in command for char in "\r\n|"):
        parser.error("command must be 1-95 characters and contain no newline or '|'")
    args.command = command
    return args


def main(argv: list[str] | None = None) -> int:
    args = parse_args(argv)
    try:
        import paho.mqtt.client as mqtt
    except ImportError:
        print(
            "Missing dependency: install paho-mqtt==2.1.0 with "
            "'python -m pip install -r requirements-actuator-mqtt.txt'",
            file=sys.stderr,
        )
        return 2

    command_topic = f"andruino/v1/{args.device_id}/cmd"
    reply_topic = f"andruino/v1/{args.device_id}/reply"
    request_id = secrets.token_hex(8)
    completed = threading.Event()
    state: dict[str, str] = {}
    command_published = False
    client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
        client_id=f"andruino-{request_id[:12]}",
    )
    client.username_pw_set(args.username, args.password)
    client.tls_set(ca_certs=args.ca_file)

    def on_connect(
        connected_client: mqtt.Client,
        _userdata: object,
        _flags: object,
        reason_code: object,
        _properties: object,
    ) -> None:
        nonlocal command_published
        if reason_code != 0:
            state["error"] = f"Broker connection rejected: {reason_code}"
            completed.set()
            return
        result, _message_id = connected_client.subscribe(reply_topic, qos=1)
        if result != mqtt.MQTT_ERR_SUCCESS:
            state["error"] = f"Could not subscribe to {reply_topic}: {result}"
            completed.set()
            return
        if command_published:
            return
        result = connected_client.publish(
            command_topic, f"{request_id}|{args.command}", qos=1
        )
        if result.rc != mqtt.MQTT_ERR_SUCCESS:
            state["error"] = f"Could not publish command: {result.rc}"
            completed.set()
        else:
            command_published = True

    def on_message(
        _connected_client: mqtt.Client,
        _userdata: object,
        message: mqtt.MQTTMessage,
    ) -> None:
        try:
            payload = message.payload.decode("utf-8")
        except UnicodeDecodeError:
            return
        received_id, separator, response = payload.partition("|")
        if separator and received_id == request_id:
            state["response"] = response
            completed.set()

    def on_disconnect(
        _connected_client: mqtt.Client,
        _userdata: object,
        _disconnect_flags: object,
        reason_code: object,
        _properties: object,
    ) -> None:
        if not completed.is_set():
            state["error"] = f"Broker disconnected before the reply: {reason_code}"
            completed.set()

    client.on_connect = on_connect
    client.on_message = on_message
    client.on_disconnect = on_disconnect
    loop_started = False
    try:
        client.connect(args.host, args.port, keepalive=30)
        client.loop_start()
        loop_started = True
        if not completed.wait(args.timeout):
            print(f"Timed out waiting for reply to request {request_id}", file=sys.stderr)
            return 1
    except (OSError, mqtt.MQTTException) as error:
        print(f"MQTT connection failed: {error}", file=sys.stderr)
        return 1
    finally:
        if client.is_connected():
            client.disconnect()
        if loop_started:
            client.loop_stop()

    if "error" in state:
        print(state["error"], file=sys.stderr)
        return 1
    response = state.get("response")
    if response is None:
        print("MQTT ended without a command response", file=sys.stderr)
        return 1
    print(response)
    return 2 if response.startswith(("ERR ", "NODE 1 ERR ")) else 0


if __name__ == "__main__":
    raise SystemExit(main())
