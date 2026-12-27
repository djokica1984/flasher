import runpy
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
module = runpy.run_path(str(ROOT / "tools" / "andruino-uart-cycle"))
Cycle = module["Cycle"]


class FakeNode:
    def __init__(self, number, angle=0, sign=1):
        self.number = number
        self.angle = angle
        self.encoder = 0
        self.sign = sign
        self.pulses = 0
        self.moves = 0
        self.stop_count = 0
        self.fail_pulse = False
        self.fail_stop = False
        self.busy = False

    def exchange(self, line, usb):
        node, command = line.split(" ", 1)
        if int(node) != self.number:
            raise AssertionError("incorrect node address")
        prefix = f"NODE {node} "
        if command == "PING":
            result = "PONG"
        elif command == "VERSION":
            result = "VERSION ATTINY1614-DRV8871-AS5600-1"
        elif command == "VDD":
            result = "VDD 5000 mV"
        elif command == "STATUS":
            motor = "FORWARD" if self.busy else "OFF"
            motion = "MOVING" if self.busy else "IDLE"
            result = (f"STATUS MOTOR {motor} VALVE OFF ENCODER {self.encoder} UPDI ENABLED "
                      f"MOTION {motion} TARGET {self.encoder} ANGLE {self.angle}")
        elif command == "MOTION_STATUS":
            result = f"MOTION_STATUS IDLE ENCODER {self.encoder} TARGET {self.encoder} ANGLE {self.angle}"
        elif command.startswith("MOVE "):
            _, direction, distance = command.split()
            delta = int(distance) * self.sign * (1 if direction == "FORWARD" else -1)
            self.encoder += delta
            self.angle = (self.angle + delta) % 4096
            self.moves += 1
            result = f"MOVE STARTED {direction} COUNTS {distance}"
        elif command == "VALVE PULSE 100":
            if self.fail_pulse:
                result = "ERR BUSY"
            else:
                self.pulses += 1
                result = "VALVE PULSE DONE MS 100"
        elif command == "STOP":
            self.stop_count += 1
            result = "ERR FAILED" if self.fail_stop else "STOPPED VALVE OFF MOTOR OFF"
        else:
            raise AssertionError(f"unexpected command: {command}")
        return prefix + result


class CycleTests(unittest.TestCase):
    def test_all_seven_nodes_complete_simulated_cycle(self):
        globals_ = Cycle.request.__globals__
        original = globals_["exchange"]
        try:
            for number in range(1, 8):
                node = FakeNode(number, angle=120 if number % 2 else 0,
                                sign=-1 if number % 2 else 1)
                globals_["exchange"] = node.exchange
                Cycle(number, None).run()
                self.assertEqual(node.pulses, 17)
                self.assertEqual(node.angle, 0)
                self.assertEqual(node.stop_count, 1)
        finally:
            globals_["exchange"] = original

    def test_failed_valve_aborts_and_stops(self):
        node = FakeNode(1)
        node.fail_pulse = True
        globals_ = Cycle.request.__globals__
        original = globals_["exchange"]
        globals_["exchange"] = node.exchange
        try:
            with self.assertRaisesRegex(RuntimeError, "ERR BUSY"):
                Cycle(1, None).run()
            self.assertEqual(node.moves, 0)
            self.assertEqual(node.stop_count, 1)
        finally:
            globals_["exchange"] = original

    def test_busy_preflight_rejects_actuation(self):
        node = FakeNode(1)
        node.busy = True
        globals_ = Cycle.request.__globals__
        original = globals_["exchange"]
        globals_["exchange"] = node.exchange
        try:
            with self.assertRaisesRegex(RuntimeError, "not idle"):
                Cycle(1, None).run()
            self.assertEqual((node.moves, node.pulses, node.stop_count), (0, 0, 1))
        finally:
            globals_["exchange"] = original

    def test_failed_final_stop_is_not_reported_as_success(self):
        node = FakeNode(1)
        node.fail_stop = True
        globals_ = Cycle.request.__globals__
        original = globals_["exchange"]
        globals_["exchange"] = node.exchange
        try:
            with self.assertRaisesRegex(RuntimeError, "final STOP"):
                Cycle(1, None).run()
        finally:
            globals_["exchange"] = original


if __name__ == "__main__":
    unittest.main()
