import os
from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
CLI = ROOT / "tools" / "andruino-flash"
SKETCH = ROOT / "andruino" / "uno" / "uno-jtag2updi-external-hv" / "jtag2updi.ino"
DEFAULT_HASH = "206fcc81f6f27e5b336c06c707729a4cb231c079f1265ab34dd40861d58a9e1c"
DLLOYDEV_HASH = "0eb791dbc75dca7583f8e32b4f8657a73c712318f328a953cc0500556db876c1"
ERASE_HASH = "276ebc8d946a07130bfb47e4fa65f917755d3819a95acad7ea5b2eed17360355"
FORCE_ERASE_HASH = "2688f428dbf3503a0c05e8d3522b51267cf4f435450cad6529dd3cfe6c2b8d9d"
FORCE_ERASE_115K_HASH = "9dc7078eead25a848b0fe1ff5663101713fe264bb39daaa3b0e528d1a865a1e9"
POWER_ON_HASH = "56566262faac2bd25c2c6863faa6577ff46b97af6219b1e96dae2ccddf95216e"
POWER_ON_57600_HASH = "3db93d2593388f8f436f528b86bd2021122eaa01081a17040c6b87cc79412702"
SENSE_A7_HASH = "913a5565c888441aecaf5dd7d9adad3547feb79a75413132ea480caf4d27d915"
SENSE_A7_RELEASE_HASH = "f118dca03c66468f46eb13a8dd17a34c223e1a3cde4e58b20a039285f0fa4e5f"
TIMING_225K_HASH = "4b28f4a846d784c83759fa05a0aab8ccddbb098d597c4dcc8ee368786831bfa9"
TIMING_57600_HASH = "e6497d282fe880b18da0cb665b17e2a99c4b0385888c25f86d3994a8d724c363"
SENSE_A6_HASH = "1c7d29e453b5e1c1385e2dc839c7a6caf5c5bf8891c006d53fa9a4374286c964"
BANDGAP_HASH = "308fbd0e09c696cfbcc02caf97648ae6d11defa62e45b1bb46f23efadde67e53"


class ExternalHvCliTest(unittest.TestCase):
    def flash_guard(self, name, mode, digest):
        with tempfile.TemporaryDirectory() as temp:
            directory = Path(temp) / "uno-jtag2updi-external-hv"
            directory.mkdir()
            image = directory / name
            image.touch()
            script = r'''
source <(sed '/^case "\$action" in/,$d' "$CLI")
sha256sum() { printf '%s  %s\n' "$TEST_HASH" "$2"; }
run_avrdude() { printf 'MOCK_FLASH\n'; }
flash_platform nano "$IMAGE" "$MODE"
'''
            return subprocess.run(
                ["bash", "-c", script],
                env={
                    **os.environ,
                    "CLI": str(CLI),
                    "IMAGE": str(image),
                    "MODE": str(mode),
                    "TEST_HASH": digest,
                },
                text=True,
                capture_output=True,
            )

    def test_variant_requires_its_own_hash(self):
        name = "jtag2updi-dlloydev.ino.hex"
        accepted = self.flash_guard(name, 2, DLLOYDEV_HASH)
        rejected = self.flash_guard(name, 2, DEFAULT_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected.returncode, 0)
        self.assertIn("Refusing unexpected external-HV", rejected.stderr)
        self.assertNotIn("MOCK_FLASH", rejected.stdout)

    def test_default_does_not_accept_variant_hash_or_path(self):
        accepted = self.flash_guard("jtag2updi.ino.hex", 1, DEFAULT_HASH)
        rejected_hash = self.flash_guard("jtag2updi.ino.hex", 1, DLLOYDEV_HASH)
        rejected_path = self.flash_guard("jtag2updi-dlloydev.ino.hex", 1, DEFAULT_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_erase_image_is_separately_gated(self):
        name = "jtag2updi-chip-erase.ino.hex"
        accepted = self.flash_guard(name, 3, ERASE_HASH)
        rejected_hash = self.flash_guard(name, 3, DLLOYDEV_HASH)
        rejected_path = self.flash_guard("jtag2updi-dlloydev.ino.hex", 3, ERASE_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_force_erase_image_is_separately_gated(self):
        name = "jtag2updi-force-erase.ino.hex"
        accepted = self.flash_guard(name, 4, FORCE_ERASE_HASH)
        rejected_hash = self.flash_guard(name, 4, ERASE_HASH)
        rejected_path = self.flash_guard("jtag2updi-chip-erase.ino.hex", 4, FORCE_ERASE_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_slow_force_erase_image_is_separately_gated(self):
        name = "jtag2updi-force-erase-115k.ino.hex"
        accepted = self.flash_guard(name, 5, FORCE_ERASE_115K_HASH)
        rejected_hash = self.flash_guard(name, 5, FORCE_ERASE_HASH)
        rejected_path = self.flash_guard("jtag2updi-force-erase.ino.hex", 5, FORCE_ERASE_115K_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_power_on_image_is_separately_gated(self):
        name = "jtag2updi-power-on-115k.ino.hex"
        accepted = self.flash_guard(name, 6, POWER_ON_HASH)
        rejected_hash = self.flash_guard(name, 6, FORCE_ERASE_115K_HASH)
        rejected_path = self.flash_guard("jtag2updi-force-erase-115k.ino.hex", 6, POWER_ON_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_slower_power_on_image_is_separately_gated(self):
        name = "jtag2updi-power-on-57600.ino.hex"
        accepted = self.flash_guard(name, 7, POWER_ON_57600_HASH)
        rejected_hash = self.flash_guard(name, 7, POWER_ON_HASH)
        rejected_path = self.flash_guard("jtag2updi-power-on-115k.ino.hex", 7, POWER_ON_57600_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_a7_sense_image_is_separately_gated(self):
        name = "jtag2updi-sense-a7.ino.hex"
        accepted = self.flash_guard(name, 8, SENSE_A7_HASH)
        rejected_hash = self.flash_guard(name, 8, POWER_ON_57600_HASH)
        rejected_path = self.flash_guard("jtag2updi-power-on-57600.ino.hex", 8, SENSE_A7_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_a7_release_image_is_separately_gated(self):
        name = "jtag2updi-sense-a7-release.ino.hex"
        accepted = self.flash_guard(name, 9, SENSE_A7_RELEASE_HASH)
        rejected_hash = self.flash_guard(name, 9, SENSE_A7_HASH)
        rejected_path = self.flash_guard("jtag2updi-sense-a7.ino.hex", 9, SENSE_A7_RELEASE_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_timing_images_are_separately_gated(self):
        for name, mode, digest, other in (
            ("jtag2updi-timing-225k.ino.hex", 10, TIMING_225K_HASH, TIMING_57600_HASH),
            ("jtag2updi-timing-57600.ino.hex", 11, TIMING_57600_HASH, TIMING_225K_HASH),
        ):
            with self.subTest(name=name):
                accepted = self.flash_guard(name, mode, digest)
                rejected_hash = self.flash_guard(name, mode, other)
                rejected_path = self.flash_guard("jtag2updi-sense-a7-release.ino.hex", mode, digest)
                self.assertEqual(accepted.returncode, 0, accepted.stderr)
                self.assertIn("MOCK_FLASH", accepted.stdout)
                self.assertNotEqual(rejected_hash.returncode, 0)
                self.assertNotEqual(rejected_path.returncode, 0)
                self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_a6_sense_image_is_separately_gated(self):
        name = "jtag2updi-sense-a6.ino.hex"
        accepted = self.flash_guard(name, 12, SENSE_A6_HASH)
        rejected_hash = self.flash_guard(name, 12, SENSE_A7_RELEASE_HASH)
        rejected_path = self.flash_guard("jtag2updi-sense-a7-release.ino.hex", 12, SENSE_A6_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_bandgap_image_is_separately_gated(self):
        name = "jtag2updi-sense-bandgap.ino.hex"
        accepted = self.flash_guard(name, 13, BANDGAP_HASH)
        rejected_hash = self.flash_guard(name, 13, SENSE_A6_HASH)
        rejected_path = self.flash_guard("jtag2updi-sense-a6.ino.hex", 13, BANDGAP_HASH)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_active_high_bandgap_image_is_separately_gated(self):
        name = "jtag2updi-sense-bandgap-d2-high.ino.hex"
        digest = "89447f72379024304077654ced88529e8eadd906b526c1f2ac1e4b1a661a5af6"
        accepted = self.flash_guard(name, 14, digest)
        rejected_hash = self.flash_guard(name, 14, BANDGAP_HASH)
        rejected_path = self.flash_guard("jtag2updi-sense-bandgap.ino.hex", 14, digest)
        self.assertEqual(accepted.returncode, 0, accepted.stderr)
        self.assertIn("MOCK_FLASH", accepted.stdout)
        self.assertNotEqual(rejected_hash.returncode, 0)
        self.assertNotEqual(rejected_path.returncode, 0)
        self.assertNotIn("MOCK_FLASH", rejected_hash.stdout + rejected_path.stdout)

    def test_firmware_options_are_mutually_exclusive(self):
        result = subprocess.run(
            [
                "bash", str(CLI), "flash-sketch", "--experimental-external-hv",
                "--experimental-external-hv-dlloydev", "--platform", "nano", str(SKETCH),
            ],
            text=True,
            capture_output=True,
        )
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Choose only one master firmware build mode", result.stderr)


if __name__ == "__main__":
    unittest.main()
