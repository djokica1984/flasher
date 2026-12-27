import runpy
import unittest
from pathlib import Path


class PreflightTests(unittest.TestCase):
    def setUp(self):
        root = Path(__file__).resolve().parents[1]
        self.module = runpy.run_path(str(root / "tools" / "andruino-uart-check"))
        self.check = self.module["check_node"]

    def test_bootloader_identity_accepts_only_selected_node_and_known_state(self):
        check = self.module["check_bootloader"]
        calls = []
        check.__globals__["frame"] = lambda node, operation, usb: (
            calls.append((node, operation, usb)) or "B2 OK I I"
        )
        self.assertEqual(check(2, None), "B2 OK I I")
        self.assertEqual(calls, [(2, "I", None)])
        for response in ("B1 OK I I", "B2 OK I X", "B2 ERR I"):
            check.__globals__["frame"] = lambda node, operation, usb: response
            with self.subTest(response=response), self.assertRaises(RuntimeError):
                check(2, None)

    def test_idle_healthy_node(self):
        replies = iter([
            "NODE 2 PONG",
            "NODE 2 VERSION ATTINY1614-DRV8871-AS5600-1",
            "NODE 2 STATUS MOTOR OFF VALVE OFF ENCODER -2 UPDI ENABLED MOTION IDLE TARGET -2 ANGLE 4000",
        ])
        self.check.__globals__["exchange"] = lambda command, usb: next(replies)
        self.assertIn("MOTION IDLE", self.check(2, None))

    def test_active_output_or_missing_sensor_fails(self):
        for status in [
            "NODE 1 STATUS MOTOR FORWARD VALVE OFF ENCODER 1 UPDI ENABLED MOTION MOVING TARGET 3 ANGLE 4",
            "NODE 1 STATUS MOTOR OFF VALVE OFF ENCODER -999999 UPDI ENABLED MOTION IDLE TARGET 0 ANGLE 4096",
        ]:
            replies = iter(["NODE 1 PONG", "NODE 1 VERSION ATTINY1614-DRV8871-AS5600-1", status])
            self.check.__globals__["exchange"] = lambda command, usb: next(replies)
            with self.assertRaises(RuntimeError):
                self.check(1, None)


if __name__ == "__main__":
    unittest.main()
