import runpy
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
module = runpy.run_path(str(ROOT / "tools" / "attiny1614-addressed-optiboot.py"))


def record(address, kind, data=b""):
    value = bytes([len(data), address >> 8, address & 0xff, kind]) + data
    return ":" + (value + bytes([-sum(value) & 0xff])).hex().upper()


class AddressedOptibootCliTests(unittest.TestCase):
    def test_valid_hex_requires_eof(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "blink.hex"
            path.write_text(record(0x1000, 0, b"\x00\x01") + "\n", encoding="ascii")
            with self.assertRaisesRegex(ValueError, "EOF"):
                module["validate_hex"](path)
            path.write_text(record(0x1000, 0, b"\x00\x01") + "\n" +
                            record(0, 1) + "\n", encoding="ascii")
            module["validate_hex"](path)

    def test_ping_requires_exact_node_pong(self):
        class Serial:
            def __init__(self):
                self.commands = []

            def write(self, command):
                self.commands.append(command)

            def read_line(self, timeout=2.0):
                return "NODE 2 PONG"

        serial = Serial()
        self.assertEqual(module["ping"](serial, 2), "NODE 2 PONG")
        self.assertEqual(serial.commands, ["2 PING"])

    def test_avrdude_args_keep_optiboot_profile(self):
        source = (ROOT / "tools" / "attiny1614-addressed-optiboot.py").read_text(
            encoding="utf-8"
        )
        self.assertIn('"t1614"', source)
        self.assertIn('"115200"', source)
        self.assertIn("flash:w:{hex_path}:i", source)
        self.assertIn('"blink"', source)
        self.assertIn("milliseconds", source)


if __name__ == "__main__":
    unittest.main()
