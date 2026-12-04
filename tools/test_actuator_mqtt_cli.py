import io
import sys
import threading
import types
import unittest
from contextlib import redirect_stderr, redirect_stdout
from types import SimpleNamespace
from unittest.mock import patch

from tools.actuator_mqtt_cli import (
    PublishResult as MqttPublishResult,
    main,
    nine_point_led_test_actions,
    parse_args,
    run_nine_point_led_test,
)


class FakePublishResult:
    rc = 0


class FakeMqttPublisher:
    def __init__(
        self,
        pending: dict[str, tuple[threading.Event, dict[str, str]]],
        fail_on_calls: dict[str, set[int]] | None = None,
        angle_response: str = "NODE 1 ANGLE 2048",
    ) -> None:
        self.pending = pending
        self.fail_on_calls = fail_on_calls or {}
        self.angle_response = angle_response
        self.call_counts: dict[str, int] = {}
        self.commands: list[str] = []

    def publish(
        self, topic: str, payload: str, qos: int = 0
    ) -> MqttPublishResult:
        if not topic.endswith("/cmd") or qos != 1:
            raise AssertionError(f"Unexpected MQTT publish target: {topic}, QoS {qos}")
        request_id, command = payload.split("|", 1)
        self.commands.append(command)
        call_count = self.call_counts.get(command, 0) + 1
        self.call_counts[command] = call_count
        responses = {
            "STOP 1": "NODE 1 STOPPED VALVE OFF MOTOR OFF",
            "PING 1": "NODE 1 PONG",
            "VERSION 1": "NODE 1 VERSION ESP01S-ATTINY85-1",
            "STATUS 1": "NODE 1 STATUS MOTOR OFF VALVE OFF",
            "ANGLE 1": self.angle_response,
            "VALVE 1 ON": "NODE 1 VALVE ON",
            "VALVE 1 OFF": "NODE 1 VALVE OFF",
            "MOTOR 1 OFF": "NODE 1 MOTOR OFF",
        }
        if call_count in self.fail_on_calls.get(command, set()):
            response = "NODE 1 ERR UART TIMEOUT"
        else:
            response = responses.get(command)
        if response is None and command.startswith("MOTOR 1 "):
            direction = command.split()[2]
            response = f"NODE 1 MOTOR {direction} STARTED MS 1000"
        if response is None:
            raise AssertionError(f"Unexpected MQTT command: {command}")
        event, result = self.pending[request_id]
        result["response"] = response
        event.set()
        return FakePublishResult()


class NinePointLedTestActionsTests(unittest.TestCase):
    def test_explicit_led_confirmation_is_required(self) -> None:
        with redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit) as raised:
                parse_args(["--nine-point-led-test"])

        self.assertEqual(raised.exception.code, 2)

    def test_traverses_nine_stations_and_returns_to_zero(self) -> None:
        actions = nine_point_led_test_actions()

        valve_stations = [point for action, point in actions if action == "VALVE"]
        motor_steps = [(action, point) for action, point in actions if action != "VALVE"]

        self.assertEqual(
            valve_stations,
            [str(point) for point in range(1, 9)]
            + [str(point) for point in range(7, -1, -1)],
        )
        self.assertEqual(len(valve_stations), 16)
        self.assertEqual(
            motor_steps,
            [("MOTOR FORWARD", str(point)) for point in range(1, 9)]
            + [("MOTOR REVERSE", str(point)) for point in range(7, -1, -1)],
        )

    def test_test_runner_acknowledges_full_cycle_and_stops(self) -> None:
        pending: dict[str, tuple[threading.Event, dict[str, str]]] = {}
        publisher = FakeMqttPublisher(pending, {"MOTOR 1 OFF": {1}})
        output = io.StringIO()

        with patch("tools.actuator_mqtt_cli.time.sleep"):
            with redirect_stdout(output), redirect_stderr(io.StringIO()):
                run_nine_point_led_test(
                    publisher,
                    "andruino/v1/actuator-node-1/cmd",
                    1.0,
                    pending,
                    threading.Lock(),
                    {},
                )

        self.assertEqual(publisher.commands.count("VALVE 1 ON"), 16)
        self.assertEqual(publisher.commands.count("MOTOR 1 FORWARD 1000"), 8)
        self.assertEqual(publisher.commands.count("MOTOR 1 REVERSE 1000"), 8)
        self.assertEqual(publisher.commands.count("ANGLE 1"), 17)
        self.assertEqual(publisher.commands.count("MOTOR 1 OFF"), 17)
        self.assertEqual(
            publisher.commands[5:10],
            [
                "MOTOR 1 FORWARD 1000",
                "MOTOR 1 OFF",
                "MOTOR 1 OFF",
                "ANGLE 1",
                "VALVE 1 ON",
            ],
        )
        self.assertEqual(publisher.commands[-1], "STOP 1")
        self.assertIn("Angle sample at station 0 (start):", output.getvalue())
        self.assertIn("NODE 1 ANGLE 2048", output.getvalue())
        self.assertIn("NINE_POINT_LED_TEST_COMPLETE: outputs OFF.", output.getvalue())

    def test_unavailable_sensor_warns_but_timed_test_completes(self) -> None:
        pending: dict[str, tuple[threading.Event, dict[str, str]]] = {}
        publisher = FakeMqttPublisher(
            pending, angle_response="NODE 1 ANGLE -1 I2C_ERROR"
        )
        output = io.StringIO()
        errors = io.StringIO()

        with patch("tools.actuator_mqtt_cli.time.sleep"):
            with redirect_stdout(output), redirect_stderr(errors):
                run_nine_point_led_test(
                    publisher,
                    "andruino/v1/actuator-node-1/cmd",
                    1.0,
                    pending,
                    threading.Lock(),
                    {},
                )

        self.assertEqual(publisher.commands.count("ANGLE 1"), 17)
        self.assertIn("AS5600 read unavailable", errors.getvalue())
        self.assertIn("NINE_POINT_LED_TEST_COMPLETE: outputs OFF.", output.getvalue())

    def test_test_fails_if_final_stop_cannot_be_confirmed(self) -> None:
        pending: dict[str, tuple[threading.Event, dict[str, str]]] = {}
        publisher = FakeMqttPublisher(pending, {"STOP 1": {2, 3}})
        output = io.StringIO()
        errors = io.StringIO()

        with patch("tools.actuator_mqtt_cli.time.sleep"):
            with redirect_stdout(output), redirect_stderr(errors):
                with self.assertRaisesRegex(RuntimeError, "Final STOP was not confirmed"):
                    run_nine_point_led_test(
                        publisher,
                        "andruino/v1/actuator-node-1/cmd",
                        1.0,
                        pending,
                        threading.Lock(),
                        {},
                    )

        self.assertNotIn("NINE_POINT_LED_TEST_COMPLETE", output.getvalue())
        self.assertIn("Remove system power", errors.getvalue())

    def test_cli_returns_success_after_completed_test(self) -> None:
        class FakeMqttException(Exception):
            pass

        class FakeReasonCode:
            is_failure = False

        class FakeMessage:
            retain = False

            def __init__(self, payload: str) -> None:
                self.payload = payload.encode("utf-8")

        class FakePahoClient:
            fail_publish = False

            def __init__(self, **_kwargs: object) -> None:
                self.on_connect = None
                self.on_subscribe = None
                self.on_message = None
                self.on_disconnect = None
                self.connected = False

            def username_pw_set(self, _username: str | None, _password: str | None) -> None:
                pass

            def tls_set(self, ca_certs: str) -> None:
                pass

            def connect(self, _host: str, _port: int, keepalive: int) -> None:
                pass

            def loop_start(self) -> None:
                self.connected = True
                self.on_connect(self, None, None, 0, None)
                self.on_subscribe(self, None, 1, [FakeReasonCode()], None)

            def subscribe(self, _topic: str, qos: int) -> tuple[int, int]:
                return 0, 1

            def publish(self, topic: str, payload: str, qos: int = 0) -> SimpleNamespace:
                if self.fail_publish:
                    raise FakeMqttException("simulated broker loss")
                if topic.endswith("/cmd"):
                    request_id, command = payload.split("|", 1)
                    responses = {
                        "STOP 1": "NODE 1 STOPPED VALVE OFF MOTOR OFF",
                        "PING 1": "NODE 1 PONG",
                        "VERSION 1": "NODE 1 VERSION ESP01S-ATTINY85-1",
                        "STATUS 1": "NODE 1 STATUS MOTOR OFF VALVE OFF",
                        "ANGLE 1": "NODE 1 ANGLE 2048",
                        "VALVE 1 ON": "NODE 1 VALVE ON",
                        "VALVE 1 OFF": "NODE 1 VALVE OFF",
                        "MOTOR 1 OFF": "NODE 1 MOTOR OFF",
                    }
                    response = responses.get(command)
                    if response is None and command.startswith("MOTOR 1 "):
                        direction = command.split()[2]
                        response = f"NODE 1 MOTOR {direction} STARTED MS 1000"
                    if response is None:
                        raise AssertionError(f"Unexpected MQTT command: {command}")
                    self.on_message(self, None, FakeMessage(f"{request_id}|{response}"))
                return SimpleNamespace(rc=0)

            def is_connected(self) -> bool:
                return self.connected

            def disconnect(self) -> None:
                self.connected = False

            def loop_stop(self) -> None:
                pass

        fake_client_module = types.ModuleType("paho.mqtt.client")
        fake_client_module.CallbackAPIVersion = SimpleNamespace(VERSION2=2)
        fake_client_module.MQTT_ERR_SUCCESS = 0
        fake_client_module.MQTTException = FakeMqttException
        fake_client_module.Client = FakePahoClient
        fake_mqtt_module = types.ModuleType("paho.mqtt")
        fake_mqtt_module.client = fake_client_module
        fake_paho_module = types.ModuleType("paho")
        fake_paho_module.mqtt = fake_mqtt_module
        fake_modules = {
            "paho": fake_paho_module,
            "paho.mqtt": fake_mqtt_module,
            "paho.mqtt.client": fake_client_module,
        }
        output = io.StringIO()

        with patch.dict(sys.modules, fake_modules):
            with patch("tools.actuator_mqtt_cli.time.sleep"):
                with redirect_stdout(output), redirect_stderr(io.StringIO()):
                    exit_code = main([
                        "--host", "broker.example",
                        "--ca-file", __file__,
                        "--nine-point-led-test",
                        "--confirm-led-only",
                    ])

        self.assertEqual(exit_code, 0)
        self.assertIn("NINE_POINT_LED_TEST_COMPLETE: outputs OFF.", output.getvalue())
        self.assertNotIn("MQTT ended without a command response", output.getvalue())

        FakePahoClient.fail_publish = True
        errors = io.StringIO()
        with patch.dict(sys.modules, fake_modules):
            with redirect_stdout(io.StringIO()), redirect_stderr(errors):
                exit_code = main([
                    "--host", "broker.example",
                    "--ca-file", __file__,
                    "--nine-point-led-test",
                    "--confirm-led-only",
                ])
        FakePahoClient.fail_publish = False

        self.assertEqual(exit_code, 1)
        self.assertIn("remove system power", errors.getvalue())


if __name__ == "__main__":
    unittest.main()
