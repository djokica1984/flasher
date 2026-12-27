import importlib.machinery
import importlib.util
import tempfile
import types
import unittest
import json
from pathlib import Path
from unittest.mock import patch


path = Path(__file__).resolve().parents[1] / "tools" / "andruino-uart-upload"
loader = importlib.machinery.SourceFileLoader("uart_upload", str(path))
spec = importlib.util.spec_from_loader(loader.name, loader)
uploader = importlib.util.module_from_spec(spec)
loader.exec_module(uploader)


def record(address, kind, data=b""):
    payload = bytes([len(data), address >> 8, address & 255, kind]) + data
    return ":" + (payload + bytes([-sum(payload) & 255])).hex().upper()


class UploadTests(unittest.TestCase):
    def load(self, lines):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "image.hex"
            path.write_text("\n".join(lines) + "\n", encoding="ascii")
            return uploader.load_hex(path)

    def test_hex_accepts_segment_entry_and_pads_pages(self):
        image = self.load([
            record(0x1000, 0, b"\x3f\xc1"),
            record(0, 3, b"\0\0\x10\0"),
            record(0, 1),
        ])
        self.assertEqual(len(image), 64)
        self.assertEqual(image[:2], b"\x3f\xc1")
        self.assertEqual(image[2:], b"\xff" * 62)

    def test_hex_rejects_bad_checksum_and_protected_address(self):
        with self.assertRaises(ValueError):
            self.load([":021000003FC100", record(0, 1)])
        with self.assertRaises(ValueError):
            self.load([record(0x0fff, 0, b"\x01\x02"), record(0, 1)])
        with self.assertRaises(ValueError):
            self.load([record(0x1000, 0, b"\x01\x02"), record(0x1000, 0, b"\x03"), record(0, 1)])
        with self.assertRaises(ValueError):
            self.load([record(0x1000, 0, b"\x01\x02"), record(0, 5, b"\0\0\x02\0"), record(0, 1)])

    def test_response_checksum_required(self):
        with patch.object(uploader, "exchange", return_value="B1 OK I I 0000"):
            with self.assertRaisesRegex(RuntimeError, "checksum"):
                uploader.frame(1, "I", None)
        response = "B1 OK I I"
        crc = uploader.binascii.crc_hqx(response.encode(), 0xffff)
        with patch.object(uploader, "exchange", return_value=f"{response} {crc:04X}"):
            self.assertEqual(uploader.frame(1, "I", None), response)

    def test_device_option_precedes_baud(self):
        result = types.SimpleNamespace(returncode=0, stdout="cli-1 SERIAL_RESPONSE reply\ncli-1 RESULT success\n", stderr="")
        with patch.object(uploader.subprocess, "run", return_value=result) as run:
            self.assertEqual(uploader.exchange("B1 I", "/dev/bus/usb/001/001"), "reply")
        self.assertEqual(run.call_args.args[0], [
            "andruino-flash", "serial", "--usb-device", "/dev/bus/usb/001/001",
            "--baud", "19200", "B1 I",
        ])

    def test_serial_response_requires_matching_terminal_result(self):
        for result in (
            types.SimpleNamespace(returncode=0, stdout="cli-1 SERIAL_RESPONSE reply\n", stderr=""),
            types.SimpleNamespace(returncode=0, stdout="cli-1 SERIAL_RESPONSE reply\ncli-2 RESULT success\n", stderr=""),
            types.SimpleNamespace(returncode=1, stdout="cli-1 SERIAL_RESPONSE reply\ncli-1 ERROR failure\n", stderr=""),
            types.SimpleNamespace(returncode=1, stdout="cli-1 SERIAL_RESPONSE ERR node response timeout\ncli-1 ERROR unrelated\n", stderr=""),
        ):
            with self.subTest(result=result), patch.object(uploader.subprocess, "run", return_value=result):
                with self.assertRaises(RuntimeError):
                    uploader.exchange("1 BOOT", None)
        timeout = types.SimpleNamespace(
            returncode=1,
            stdout="cli-1 SERIAL_RESPONSE ERR node response timeout\ncli-1 ERROR ERR node response timeout\n",
            stderr="",
        )
        with patch.object(uploader.subprocess, "run", return_value=timeout):
            with self.assertRaises(TimeoutError):
                uploader.exchange("1 BOOT", None)

    def test_manifest_binds_image_to_node(self):
        with tempfile.TemporaryDirectory() as directory:
            image = Path(directory) / "application.hex"
            manifest = Path(directory) / "manifest.json"
            image.write_bytes(b"image")
            manifest.write_text(json.dumps({
                "format": 1, "mcu": "attiny1614", "node": 1,
                "application_sha256": uploader.hashlib.sha256(b"image").hexdigest(),
            }), encoding="utf-8")
            uploader.check_manifest(manifest, image, 1)
            with self.assertRaisesRegex(ValueError, "node"):
                uploader.check_manifest(manifest, image, 2)
            image.write_bytes(b"different")
            with self.assertRaisesRegex(ValueError, "manifest"):
                uploader.check_manifest(manifest, image, 1)

    def test_upload_aborts_on_failed_chunk(self):
        calls = []

        def fake_frame(node, command, usb):
            calls.append(command)
            if command == "I":
                return "B1 OK I I"
            if command.startswith("B "):
                return "B1 OK B"
            return "B1 ERR W"

        with patch.object(uploader, "exchange", return_value="NODE 1 BOOT READY"), \
             patch.object(uploader, "frame", side_effect=fake_frame):
            with self.assertRaisesRegex(RuntimeError, "write rejected"):
                uploader.upload(1, b"\x01" * 64, None)
        self.assertNotIn("C", calls)

    def test_uploader_against_c_protocol_simulator(self):
        root = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as directory:
            executable = Path(directory) / "protocol-sim"
            uploader.subprocess.run([
                "cc", "-std=c11", "-Wall", "-Wextra", "-Werror",
                str(root / "tests" / "uart_boot_sim.c"),
                str(root / "andruino" / "attiny1614" / "AddressableBootloader" / "protocol.c"),
                "-o", str(executable),
            ], check=True)
            with uploader.subprocess.Popen([str(executable)], stdin=uploader.subprocess.PIPE,
                                           stdout=uploader.subprocess.PIPE, text=True) as sim:
                def send(command):
                    sim.stdin.write(command + "\n")
                    sim.stdin.flush()
                    return sim.stdout.readline().strip()

                def exchange(command, usb):
                    if command == "1 BOOT":
                        raise TimeoutError("already in bootloader")
                    message = send(command)
                    crc = uploader.binascii.crc_hqx(message.encode(), 0xffff)
                    return f"{message} {crc:04X}"

                image = bytes(range(64))
                with patch.object(uploader, "exchange", side_effect=exchange):
                    uploader.upload(1, image, None)
                self.assertEqual(send("@VALID"), "1")
                self.assertEqual(bytes(int(send(f"@READ {i}")) for i in range(len(image))), image)


if __name__ == "__main__":
    unittest.main()
