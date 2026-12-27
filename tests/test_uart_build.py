import runpy
import tempfile
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
build = runpy.run_path(str(ROOT / "tools" / "build-addressable-uart"))


def record(address, kind, data=b""):
    value = bytes([len(data), address >> 8, address & 255, kind]) + data
    return ":" + (value + bytes([-sum(value) & 255])).hex().upper()


class BuildTests(unittest.TestCase):
    def test_bootloader_range_and_checksum(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bootloader.hex"
            path.write_text(record(0, 0, b"\x01\x02") + "\n" + record(0, 1) + "\n", encoding="ascii")
            build["check_boot_hex"](path)
            path.write_text(record(0, 0, b"\x01\x02") + "\n" +
                            record(0x0fff, 0, b"\x01\x02") + "\n" +
                            record(0, 1) + "\n", encoding="ascii")
            with self.assertRaisesRegex(ValueError, "exceeds"):
                build["check_boot_hex"](path)
            path.write_text(":02000000010200\n" + record(0, 1) + "\n", encoding="ascii")
            with self.assertRaisesRegex(ValueError, "checksum"):
                build["check_boot_hex"](path)


if __name__ == "__main__":
    unittest.main()
