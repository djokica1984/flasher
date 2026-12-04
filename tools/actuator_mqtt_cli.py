#!/usr/bin/env python3
"""Send a pair-level command or watch actuator status over MQTT/TLS."""

from __future__ import annotations

import argparse
import os
import re
import secrets
import sys
import threading
import time
from pathlib import Path
from typing import Protocol

LED_TEST_MOTOR_STEP_MS = 1000
LED_TEST_VALVE_PULSE_MS = 700
LED_TEST_STATION_PAUSE_MS = 1000


class PublishResult(Protocol):
    rc: int


class MqttPublisher(Protocol):
    def publish(self, topic: str, payload: str, qos: int = 0) -> PublishResult: ...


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
    mode = parser.add_mutually_exclusive_group(required=True)
    mode.add_argument(
        "--command", help='e.g. "STATUS 1" or "MOVE 1 FORWARD 80"'
    )
    mode.add_argument(
        "--watch-status",
        action="store_true",
        help="subscribe to status until interrupted; marks retained and live messages",
    )
    mode.add_argument(
        "--nine-point-led-test",
        action="store_true",
        help="run a timed nine-station LED demonstration without encoder feedback",
    )
    parser.add_argument(
        "--confirm-led-only",
        action="store_true",
        help="required for --nine-point-led-test; confirms outputs are LED-only",
    )
    args = parser.parse_args(argv)
    if args.nine_point_led_test != args.confirm_led_only:
        parser.error("--nine-point-led-test requires --confirm-led-only")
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
    if args.command is not None:
        command = args.command.strip().upper()
        if not command or len(command) >= 96 or any(char in command for char in "\r\n|"):
            parser.error("command must be 1-95 characters and contain no newline or '|'")
        args.command = command
    return args


def nine_point_led_test_actions() -> list[tuple[str, str]]:
    actions = []
    for point in range(1, 9):
        actions.append(("MOTOR FORWARD", str(point)))
        actions.append(("VALVE", str(point)))
    for point in range(7, -1, -1):
        actions.append(("MOTOR REVERSE", str(point)))
        actions.append(("VALVE", str(point)))
    return actions


def publish_test_command(
    client: MqttPublisher,
    command_topic: str,
    timeout: float,
    pending: dict[str, tuple[threading.Event, dict[str, str]]],
    pending_lock: threading.Lock,
    connection_state: dict[str, str],
    command: str,
) -> str:
    request_id = secrets.token_hex(8)
    completed = threading.Event()
    result: dict[str, str] = {}
    with pending_lock:
        pending[request_id] = (completed, result)

    publish_result = client.publish(
        command_topic, f"{request_id}|{command}", qos=1
    )
    if publish_result.rc != 0:
        with pending_lock:
            pending.pop(request_id, None)
        raise RuntimeError(f"Could not publish {command}: {publish_result.rc}")
    try:
        received = completed.wait(timeout)
    except KeyboardInterrupt:
        with pending_lock:
            pending.pop(request_id, None)
        raise
    if not received:
        with pending_lock:
            pending.pop(request_id, None)
        raise TimeoutError(f"Timed out waiting for reply to {command}")

    with pending_lock:
        pending.pop(request_id, None)
    response = result.get("response")
    if response is None:
        raise RuntimeError(
            connection_state.get("error", f"MQTT ended without a reply to {command}")
        )
    print(f"> {command}\n< {response}", flush=True)
    if response.startswith(("ERR ", "NODE 1 ERR ")):
        raise RuntimeError(f"Command rejected: {response}")
    return response


def run_nine_point_led_test(
    client: MqttPublisher,
    command_topic: str,
    timeout: float,
    pending: dict[str, tuple[threading.Event, dict[str, str]]],
    pending_lock: threading.Lock,
    connection_state: dict[str, str],
) -> None:
    def command(value: str) -> str:
        return publish_test_command(
            client, command_topic, timeout, pending, pending_lock,
            connection_state, value
        )

    def deactivate(value: str, expected_prefix: str, description: str) -> str:
        for attempt in range(2):
            try:
                response = command(value)
            except (RuntimeError, TimeoutError):
                if attempt == 0:
                    print(
                        f"{description} acknowledgement failed; retrying the "
                        "safe OFF/STOP command once.",
                        file=sys.stderr,
                    )
                    continue
                raise
            if not response.startswith(expected_prefix):
                raise RuntimeError(f"{description} was not confirmed: {response}")
            return response
        raise RuntimeError(f"{description} was not confirmed")

    print(
        "Timed LED-only demo: 9 stations, 8 forward and 8 reverse steps, "
        "16 valve pulses. Motor moves first; angle is sampled but never used "
        "to wait for a target.",
        flush=True,
    )

    def sample_angle(point: str) -> None:
        print(f"Angle sample at station {point}:", flush=True)
        response = command("ANGLE 1")
        if response.startswith("NODE 1 ANGLE -1"):
            print(
                f"WARNING: AS5600 read unavailable at station {point}; "
                "the timed test will continue without position feedback.",
                file=sys.stderr,
            )

    stop_confirmed = False
    try:
        deactivate("STOP 1", "NODE 1 STOPPED", "Initial STOP")
        if not command("PING 1").startswith("NODE 1 PONG"):
            raise RuntimeError("ATtiny85 PING preflight failed")
        version = command("VERSION 1")
        if "ATTINY85" not in version:
            raise RuntimeError(f"Unexpected actuator firmware version: {version}")
        status = command("STATUS 1")
        if "MOTOR OFF" not in status or "VALVE OFF" not in status:
            raise RuntimeError(f"Outputs were not idle before the test: {status}")
        sample_angle("0 (start)")

        for action, point in nine_point_led_test_actions():
            if action == "VALVE":
                print(f"Station {point}: valve LED pulse", flush=True)
                if not command("VALVE 1 ON").startswith("NODE 1 VALVE ON"):
                    raise RuntimeError(f"Valve pulse rejected at station {point}")
                time.sleep(LED_TEST_VALVE_PULSE_MS / 1000)
                deactivate(
                    "VALVE 1 OFF", "NODE 1 VALVE OFF",
                    f"Valve LED at station {point}",
                )
                time.sleep(LED_TEST_STATION_PAUSE_MS / 1000)
            else:
                direction = action.removeprefix("MOTOR ")
                print(f"Step to station {point}: motor {direction}", flush=True)
                if not command(
                    f"MOTOR 1 {direction} {LED_TEST_MOTOR_STEP_MS}"
                ).startswith(f"NODE 1 MOTOR {direction} STARTED"):
                    raise RuntimeError(f"Motor step rejected at station {point}")
                time.sleep(LED_TEST_MOTOR_STEP_MS / 1000 + 0.05)
                deactivate(
                    "MOTOR 1 OFF", "NODE 1 MOTOR OFF",
                    f"Motor output at station {point}",
                )
                sample_angle(point)

        final_status = command("STATUS 1")
        if "MOTOR OFF" not in final_status or "VALVE OFF" not in final_status:
            raise RuntimeError(f"Outputs were not idle at test completion: {final_status}")
    finally:
        try:
            deactivate("STOP 1", "NODE 1 STOPPED", "Final STOP")
            stop_confirmed = True
        except (RuntimeError, TimeoutError) as error:
            print(
                f"WARNING: Could not confirm STOP ({error}). "
                "Remove system power before further testing.",
                file=sys.stderr,
            )
    if not stop_confirmed:
        raise RuntimeError("Final STOP was not confirmed")
    print("NINE_POINT_LED_TEST_COMPLETE: outputs OFF.", flush=True)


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
    status_topic = f"andruino/v1/{args.device_id}/status"
    request_id = secrets.token_hex(8)
    completed = threading.Event()
    ready = threading.Event()
    watcher_stopped = threading.Event()
    state: dict[str, str] = {}
    pending: dict[str, tuple[threading.Event, dict[str, str]]] = {}
    pending_lock = threading.Lock()
    command_published = False
    pending_subscribe_mid: int | None = None
    intentional_disconnect = False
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
        nonlocal pending_subscribe_mid
        if reason_code != 0:
            state["error"] = f"Broker connection rejected: {reason_code}"
            completed.set()
            ready.set()
            watcher_stopped.set()
            return
        topic = status_topic if args.watch_status else reply_topic
        result, pending_subscribe_mid = connected_client.subscribe(topic, qos=1)
        if result != mqtt.MQTT_ERR_SUCCESS:
            state["error"] = f"Could not subscribe to {topic}: {result}"
            completed.set()
            ready.set()
            watcher_stopped.set()

    def on_subscribe(
        _connected_client: mqtt.Client,
        _userdata: object,
        message_id: int,
        reason_codes: list[object],
        _properties: object,
    ) -> None:
        nonlocal command_published
        if message_id != pending_subscribe_mid:
            return
        failure = next(
            (reason_code for reason_code in reason_codes if reason_code.is_failure),
            None,
        )
        if failure is not None:
            topic = status_topic if args.watch_status else reply_topic
            state["error"] = f"Broker rejected subscription to {topic}: {failure}"
            completed.set()
            ready.set()
            watcher_stopped.set()
            return
        ready.set()
        if args.watch_status or args.nine_point_led_test or command_published:
            return
        result = _connected_client.publish(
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
        if args.watch_status:
            marker = "retained" if message.retain else "live"
            print(f"[{marker}] {payload}", flush=True)
            return
        received_id, separator, response = payload.partition("|")
        if args.nine_point_led_test and separator:
            with pending_lock:
                pending_reply = pending.get(received_id)
            if pending_reply is not None:
                pending_reply[1]["response"] = response
                pending_reply[0].set()
            return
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
        if intentional_disconnect:
            return
        if args.watch_status:
            state["error"] = f"Broker disconnected: {reason_code}"
            watcher_stopped.set()
        elif args.nine_point_led_test:
            state["error"] = f"Broker disconnected: {reason_code}"
            with pending_lock:
                waiting = [item[0] for item in pending.values()]
            for event in waiting:
                event.set()
        elif not completed.is_set():
            state["error"] = f"Broker disconnected before the reply: {reason_code}"
            completed.set()

    client.on_connect = on_connect
    client.on_subscribe = on_subscribe
    client.on_message = on_message
    client.on_disconnect = on_disconnect
    loop_started = False
    try:
        client.connect(args.host, args.port, keepalive=30)
        client.loop_start()
        loop_started = True
        if not ready.wait(args.timeout):
            message = state.get("error", "Timed out connecting or subscribing")
            print(message, file=sys.stderr)
            return 1
        if "error" in state:
            print(state["error"], file=sys.stderr)
            return 1
        if args.watch_status:
            print(f"Watching {status_topic}; press Ctrl+C to stop.", flush=True)
            try:
                while not watcher_stopped.wait(1):
                    pass
            except KeyboardInterrupt:
                return 0
        elif args.nine_point_led_test:
            try:
                run_nine_point_led_test(
                    client,
                    command_topic,
                    args.timeout,
                    pending,
                    pending_lock,
                    state,
                )
                return 0
            except KeyboardInterrupt:
                print(
                    "LED test interrupted; final STOP was attempted. Verify outputs "
                    "are off, and remove system power if their state is uncertain.",
                    file=sys.stderr,
                )
                return 130
            except (RuntimeError, TimeoutError) as error:
                print(f"LED test failed: {error}", file=sys.stderr)
                return 1
        elif not completed.wait(args.timeout):
            print(f"Timed out waiting for reply to request {request_id}", file=sys.stderr)
            return 1
    except (OSError, mqtt.MQTTException) as error:
        if args.nine_point_led_test:
            print(
                f"LED test MQTT failure: {error}. If outputs may be active, "
                "remove system power before further testing.",
                file=sys.stderr,
            )
        else:
            print(f"MQTT connection failed: {error}", file=sys.stderr)
        return 1
    finally:
        intentional_disconnect = True
        if client.is_connected():
            client.disconnect()
        if loop_started:
            client.loop_stop()

    if "error" in state:
        print(state["error"], file=sys.stderr)
        return 1
    if args.watch_status:
        return 0
    response = state.get("response")
    if response is None:
        print("MQTT ended without a command response", file=sys.stderr)
        return 1
    print(response)
    return 2 if response.startswith(("ERR ", "NODE 1 ERR ")) else 0


if __name__ == "__main__":
    raise SystemExit(main())
