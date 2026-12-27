import runpy
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
module = runpy.run_path(str(ROOT / "tools" / "andruino-uart-suite"))
run_suite = module["run_suite"]


class SuiteTests(unittest.TestCase):
    def test_preflight_led_and_actuation_each_address(self):
        state = []
        globals_ = run_suite.__globals__
        originals = {name: globals_[name] for name in ("check_node", "exchange", "Cycle")}

        class FakeCycle:
            def __init__(self, node, usb):
                self.node = node

            def run(self):
                state.append(("cycle", self.node))

        try:
            globals_["check_node"] = lambda node, usb: f"node {node} checked"
            globals_["exchange"] = lambda line, usb: f"NODE {line}"
            globals_["Cycle"] = FakeCycle
            run_suite([1, 2], None, actuate=True)
            self.assertEqual(state, [("cycle", 1), ("cycle", 2)])
        finally:
            globals_.update(originals)

    def test_invalid_later_image_blocks_every_upload(self):
        globals_ = run_suite.__globals__
        original = globals_["uploader"]
        uploads = []

        def verify(manifest, image, node):
            if node == 2:
                raise ValueError("wrong image")

        try:
            globals_["uploader"] = {
                "check_manifest": verify,
                "load_hex": lambda path: b"image",
                "upload": lambda node, image, usb: uploads.append(node),
            }
            with self.assertRaisesRegex(ValueError, "wrong image"):
                run_suite([1, 2], None, Path("/unused"))
            self.assertEqual(uploads, [])
        finally:
            globals_["uploader"] = original


if __name__ == "__main__":
    unittest.main()
