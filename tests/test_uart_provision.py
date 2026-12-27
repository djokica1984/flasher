import hashlib
import json
import runpy
import tempfile
import types
import unittest
from pathlib import Path
from unittest.mock import patch


ROOT = Path(__file__).resolve().parents[1]
module = runpy.run_path(str(ROOT / "tools" / "andruino-uart-provision"))


class ProvisionTests(unittest.TestCase):
    def test_command_is_regular_updi_with_explicit_verification(self):
        args = module["command"](Path("/shared/boot.hex"), Path("/shared/meta.hex"), "/dev/bus/usb/1/2")
        self.assertEqual(args[:5], ["andruino-flash", "run", "--usb-device", "/dev/bus/usb/1/2", "--"])
        self.assertIn("jtag2updi", args)
        self.assertEqual(args[args.index("-b") + 1], "19200")
        self.assertNotIn("--experimental-hv-recovery", args)
        for value in ("eeprom:v:/shared/meta.hex:i", "flash:v:/shared/boot.hex:i",
                      "fuse1:v:0xE5:m", "fuse5:v:0xC6:m", "fuse8:v:0x10:m"):
            self.assertIn(value, args)

    def test_manifest_binds_address_and_bootloader(self):
        with tempfile.TemporaryDirectory() as directory:
            boot = Path(directory) / "bootloader.hex"
            manifest = Path(directory) / "manifest.json"
            boot.write_text(":020000000102FB\n:00000001FF\n", encoding="ascii")
            data = {
                "format": 1, "mcu": "attiny1614", "node": 1,
                "boot_start": "0x0000", "application_start": "0x1000",
                "bootloader_sha256": hashlib.sha256(boot.read_bytes()).hexdigest(),
            }
            manifest.write_text(json.dumps(data), encoding="utf-8")
            module["validate_manifest"](manifest, boot, 1)
            with self.assertRaises(ValueError):
                module["validate_manifest"](manifest, boot, 2)
            boot.write_text(":00000001FF\n", encoding="ascii")
            with self.assertRaises(ValueError):
                module["validate_manifest"](manifest, boot, 1)

    def test_failure_does_not_report_success_or_leave_metadata_file(self):
        provision = module["provision"]
        with tempfile.TemporaryDirectory() as directory:
            boot = Path(directory) / "bootloader.hex"
            boot.write_text("test", encoding="ascii")
            result = types.SimpleNamespace(returncode=1, stdout="cli-1 ERROR failure\n", stderr="")
            with patch.object(provision.__globals__["subprocess"], "run", return_value=result):
                with self.assertRaises(RuntimeError):
                    provision(boot, None)
            self.assertEqual(list(Path(directory).iterdir()), [boot])

    def test_success_requires_terminal_result(self):
        provision = module["provision"]
        with tempfile.TemporaryDirectory() as directory:
            boot = Path(directory) / "bootloader.hex"
            boot.write_text("test", encoding="ascii")
            result = types.SimpleNamespace(returncode=0, stdout="no terminal result\n", stderr="")
            with patch.object(provision.__globals__["subprocess"], "run", return_value=result):
                with self.assertRaises(RuntimeError):
                    provision(boot, None)


if __name__ == "__main__":
    unittest.main()
