import importlib.machinery
import importlib.util
import io
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "andruino-voltage-estimate"
LOADER = importlib.machinery.SourceFileLoader("voltage_estimate", str(TOOL))
SPEC = importlib.util.spec_from_loader(LOADER.name, LOADER)
ESTIMATOR = importlib.util.module_from_spec(SPEC)
LOADER.exec_module(ESTIMATOR)


class FakeHardware:
    def __init__(self, hv_code=820, fail_command=None, bandgap=225, d2_active_high=False):
        self.hv_code = hv_code
        self.fail_command = fail_command
        self.bandgap = bandgap
        self.d2_active_high = d2_active_high
        self.commands = []
        self.mode = "off"

    def __call__(self, arguments):
        if arguments == ["devices"]:
            return ["test USB_DEVICE path=/dev/bus/usb/001/008 VID=1a86 PID=7523",
                    "test RESULT success"]
        command = arguments[-1]
        self.commands.append(command)
        if command == self.fail_command:
            raise ValueError(f"{command} failed")
        connected = int(self.d2_active_high)
        isolated = 1 - connected
        responses = {
            "@VOLTAGE_HW": "OK VOLTAGE D2_ACTIVE_HIGH=1",
            "@RECOVERY_STATUS": f"OK D2={isolated} D3=0 D7=0 HV=0 STEP=0",
            "@A6_VREF": f"OK A6 ADC=1020 VBG={self.bandgap}",
            "@UPDI_TEST_IDLE": f"OK TEST IDLE D6=1 D2={connected} D3=0",
            "@UPDI_TEST_LOW": f"OK TEST LOW D6=0 D2={connected} D3=0",
            "@UPDI_TEST_OFF": f"OK TEST OFF D6=Z D2={isolated} D3=0",
            "@A7_HV_VREF": f"OK A7 OFF=0 PRE=1 HV={self.hv_code} EARLY=39 POST=11 VBG={self.bandgap}",
        }
        if command == "@UPDI_TEST_IDLE":
            self.mode = "high"
        elif command == "@UPDI_TEST_LOW":
            self.mode = "low"
        elif command == "@UPDI_TEST_OFF":
            self.mode = "off"
        if command == "@A7_VREF":
            code = {"high": 300, "low": 1, "off": 3}[self.mode]
            response = f"OK A7 ADC={code} VBG={self.bandgap}"
        else:
            response = responses[command]
        return [f"test SERIAL_RESPONSE {response}", "test RESULT success"]


class VoltageEstimateTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.directory = Path(self.temp.name)
        self.config = self.directory / "config.json"
        self.settings = {
            "adc_reference_v": 3.3,
            "adc_bits": 10,
            "channels": {
                "A6": {"connection": "direct"},
                "A7": {"connection": "divider", "upper_ohms": 15000, "lower_ohms": 10000},
            },
        }
        self.write_config()

    def write_config(self):
        self.config.write_text(json.dumps(self.settings), encoding="utf-8")

    def run_tool(self, *args):
        return subprocess.run(
            [sys.executable, str(TOOL), "--config", str(self.config), *args],
            text=True,
            capture_output=True,
        )

    def test_direct_and_divided_readings_use_configured_values(self):
        result = self.run_tool("--reading", "A6:VDD:512", "--reading", "A7:UPDI:512")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("- VDD: 1.65 V", result.stdout)
        self.assertIn("- UPDI: 4.13 V", result.stdout)
        self.assertNotIn("ADC=1.652 V", result.stdout)
        detailed = self.run_tool("--reading", "A7:UPDI:512", "--details")
        self.assertEqual(detailed.returncode, 0, detailed.stderr)
        self.assertIn("- UPDI: 4.13 V (A7 512/1023, ADC=1.652 V)", detailed.stdout)

    def test_pulse_log_extracts_all_fields_and_warns_at_rails(self):
        log = self.directory / "pulse.log"
        log.write_text(
            "cli-test START\n"
            "cli-test SERIAL_RESPONSE OK A7 OFF=0 PRE=10 HV=1023 EARLY=50 POST=8\n"
            "cli-test RESULT success\n",
            encoding="utf-8",
        )
        result = self.run_tool("--log", str(log))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("- HV: 8.25 V", result.stdout)
        self.assertIn("full scale: possibly clipped", result.stdout)
        self.assertIn("zero scale: possibly clipped", result.stdout)
        self.assertIn("- EARLY:", result.stdout)

    def test_readings_file_keeps_capture_time_and_rejects_non_integer_codes(self):
        readings = self.directory / "readings.json"
        data = {"captured_at": "2026-12-27T09:35:52Z", "readings": [
            {"channel": "A7", "label": "high", "adc": 512},
        ]}
        readings.write_text(json.dumps(data), encoding="utf-8")
        result = self.run_tool("--readings-file", str(readings))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("captured 2026-12-27T09:35:52Z", result.stdout)
        self.assertIn("- high: 4.13 V", result.stdout)
        data["readings"][0]["adc"] = 512.5
        readings.write_text(json.dumps(data), encoding="utf-8")
        result = self.run_tool("--readings-file", str(readings))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("ADC code must be an integer", result.stderr)

    def test_ranges_pair_levels_and_show_individual_samples_in_details(self):
        readings = self.directory / "ranges.json"
        data = {"captured_at": "one session", "readings": [
            {"channel": "A6", "label": "VDD", "adc": [510, 512]},
            {"channel": "A7", "label": "UPDI low", "adc": [1, 2]},
            {"channel": "A7", "label": "UPDI high", "adc": [500, 512]},
        ]}
        readings.write_text(json.dumps(data), encoding="utf-8")
        result = self.run_tool("--readings-file", str(readings))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("- VDD: [1.65-1.65] V", result.stdout)
        self.assertIn("- UPDI high / low: [4.03-4.13] V / [0.01-0.02] V", result.stdout)
        self.assertNotIn("ADC=", result.stdout)
        detailed = self.run_tool("--readings-file", str(readings), "--details")
        self.assertEqual(detailed.returncode, 0, detailed.stderr)
        self.assertIn("UPDI low: A7 1/1023, ADC=0.003 V, node=0.008 V", detailed.stdout)
        self.assertIn("UPDI high: A7 512/1023, ADC=1.652 V, node=4.129 V", detailed.stdout)
        self.assertIn("VDD: A6 510/1023", detailed.stdout)

    def test_ranges_warn_for_any_sample_at_or_near_adc_rails(self):
        result = self.run_tool(
            "--reading", "A6:VDD:0", "--reading", "A6:VDD:1003",
            "--reading", "A6:VDD:1023",
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("- VDD: [0.00-3.30] V", result.stdout)
        self.assertIn("zero scale: possibly clipped", result.stdout)
        self.assertIn("near full scale: limited headroom", result.stdout)
        self.assertIn("full scale: possibly clipped", result.stdout)

    def test_ranges_do_not_combine_sources_or_channels(self):
        readings = self.directory / "first.json"
        other = self.directory / "second.json"
        readings.write_text(json.dumps({"captured_at": "first", "readings": [
            {"channel": "A6", "label": "UPDI high", "adc": [500, 512]},
            {"channel": "A7", "label": "UPDI low", "adc": [1, 2]},
        ]}), encoding="utf-8")
        other.write_text(json.dumps({"captured_at": "second", "readings": [
            {"channel": "A7", "label": "UPDI high", "adc": [500, 512]},
        ]}), encoding="utf-8")
        result = self.run_tool("--readings-file", str(readings), "--readings-file", str(other))
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertNotIn("UPDI high / low", result.stdout)
        self.assertEqual(result.stdout.count("- UPDI high:"), 2)
        self.assertIn("captured first", result.stdout)
        self.assertIn("captured second", result.stdout)

    def test_invalid_sample_arrays_fail_without_partial_output(self):
        readings = self.directory / "bad-ranges.json"
        for codes in ([], [1, True], [1, 1024], [1, 2.5]):
            readings.write_text(json.dumps({"readings": [
                {"channel": "A7", "label": "UPDI", "adc": codes},
            ]}), encoding="utf-8")
            result = self.run_tool("--readings-file", str(readings))
            with self.subTest(codes=codes):
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("ERROR:", result.stderr)
                self.assertNotIn("Offline voltage estimates", result.stdout)

    def test_live_collects_five_per_level_and_restores_isolation(self):
        hardware = FakeHardware()
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
            readings = ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None)
        counts = {}
        for reading in readings:
            counts[reading.label] = counts.get(reading.label, 0) + 1
        self.assertEqual(counts, {"VDD": 5, "UPDI high": 5, "UPDI low": 5,
                                  "HV high": 5, "HV low": 5})
        self.assertEqual(hardware.commands.count("@A7_HV_VREF"), 5)
        self.assertEqual(hardware.commands[-2:], ["@UPDI_TEST_OFF", "@RECOVERY_STATUS"])

    def test_active_high_build_is_identified_and_uses_inverted_d2_states(self):
        hardware = FakeHardware(d2_active_high=True)
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
            readings = ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None, True)
        self.assertEqual(len(readings), 25)
        self.assertEqual(hardware.commands[:2], ["@VOLTAGE_HW", "@RECOVERY_STATUS"])
        self.assertEqual(hardware.commands.count("@A7_HV_VREF"), 5)
        self.assertEqual(hardware.commands[-2:], ["@UPDI_TEST_OFF", "@RECOVERY_STATUS"])

    def test_active_high_requires_matching_firmware_before_any_switch_or_pulse(self):
        hardware = FakeHardware(fail_command="@VOLTAGE_HW")
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
            with self.assertRaisesRegex(ValueError, "@VOLTAGE_HW failed"):
                ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None, True)
        self.assertEqual(hardware.commands, ["@VOLTAGE_HW"])

    def test_active_high_rejects_connected_initial_state(self):
        hardware = FakeHardware()
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
            with self.assertRaisesRegex(ValueError, "unexpected recovery status"):
                ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None, True)
        self.assertEqual(hardware.commands, ["@VOLTAGE_HW", "@RECOVERY_STATUS"])

    def test_live_command_prints_the_five_measured_ranges(self):
        self.settings["adc_reference_v"] = 4.6
        self.settings["channels"]["A7"]["upper_ohms"] = 20000
        self.write_config()
        hardware = FakeHardware()
        output = io.StringIO()
        arguments = [str(TOOL), "--config", str(self.config), "--live",
                     "--confirm-hv-peak-verified"]
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware), \
             mock.patch.object(sys, "argv", arguments), \
             mock.patch("sys.stdout", output):
            self.assertEqual(ESTIMATOR.main(), 0)
        self.assertIn("- VDD: [4.99-4.99] V", output.getvalue())
        self.assertIn("- UPDI high / low: [4.40-4.40] V / [0.01-0.01] V", output.getvalue())
        self.assertIn("- HV high / low: [12.03-12.03] V / [0.04-0.04] V", output.getvalue())
        self.assertIn("nominal 1.1 V bandgap; uncalibrated", output.getvalue())
        self.assertIn("- Nano AVCC estimate: [5.00-5.00] V", output.getvalue())

    def test_live_reports_out_of_range_and_clipped_samples_without_stopping(self):
        self.settings["adc_reference_v"] = 5.0
        self.settings["channels"]["A7"]["upper_ohms"] = 20000
        self.write_config()
        arguments = [str(TOOL), "--config", str(self.config), "--live",
                     "--confirm-hv-peak-verified"]
        for code, voltage, warning in (
            (875, "12.83", "estimated HV outside 11.5-12.5 V"),
            (1023, "15.00", "full scale: possibly clipped"),
        ):
            with self.subTest(code=code):
                hardware = FakeHardware(hv_code=code)
                output = io.StringIO()
                with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware), \
                     mock.patch.object(sys, "argv", arguments), \
                     mock.patch("sys.stdout", output):
                    self.assertEqual(ESTIMATOR.main(), 0)
                self.assertEqual(hardware.commands.count("@A7_HV_VREF"), 5)
                self.assertIn(f"- HV high / low: [{voltage}-{voltage}] V", output.getvalue())
                self.assertIn(warning, output.getvalue())
                self.assertEqual(hardware.commands[-2:], ["@UPDI_TEST_OFF", "@RECOVERY_STATUS"])

    def test_live_failure_does_not_pulse_and_still_isolates(self):
        hardware = FakeHardware(fail_command="@A7_VREF")
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
            with self.assertRaisesRegex(ValueError, "@A7_VREF failed"):
                ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None)
        self.assertNotIn("@A7_HV_VREF", hardware.commands)
        self.assertEqual(hardware.commands[-2:], ["@UPDI_TEST_OFF", "@RECOVERY_STATUS"])

    def test_live_does_not_retry_a_failed_hv_command(self):
        hardware = FakeHardware(fail_command="@A7_HV_VREF")
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
            with self.assertRaisesRegex(ValueError, "@A7_HV_VREF failed"):
                ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None)
        self.assertEqual(hardware.commands.count("@A7_HV_VREF"), 1)
        self.assertEqual(hardware.commands[-2:], ["@UPDI_TEST_OFF", "@RECOVERY_STATUS"])

    def test_live_reports_both_collection_and_cleanup_failures(self):
        hardware = FakeHardware()

        def failing_hardware(arguments):
            if arguments[-1] in ("@A7_VREF", "@UPDI_TEST_OFF"):
                raise ValueError(f"{arguments[-1]} failed")
            return hardware(arguments)

        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=failing_hardware):
            with self.assertRaisesRegex(ValueError, "@A7_VREF failed.*@UPDI_TEST_OFF failed"):
                ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None)

    def test_live_uses_each_bandgap_sample_not_configured_reference(self):
        del self.settings["adc_reference_v"]
        self.write_config()
        hardware = FakeHardware()
        def different_bandgap(arguments):
            result = hardware(arguments)
            if arguments[-1] == "@A7_VREF":
                result[0] = result[0].replace("VBG=225", "VBG=250")
            return result
        output = io.StringIO()
        arguments = [str(TOOL), "--config", str(self.config), "--live",
                     "--confirm-hv-peak-verified", "--details"]
        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=different_bandgap), \
             mock.patch.object(sys, "argv", arguments), \
             mock.patch("sys.stdout", output):
            self.assertEqual(ESTIMATOR.main(), 0)
        self.assertIn("- Nano AVCC estimate: [4.50-5.00] V", output.getvalue())
        self.assertIn("- UPDI high / low: [3.30-3.30] V", output.getvalue())
        self.assertIn("VBG=250/1023, AVCC~4.501 V", output.getvalue())

    def test_live_rejects_bad_bandgap_before_hv(self):
        for code in (0, 1023):
            hardware = FakeHardware(bandgap=code)
            with self.subTest(code=code), mock.patch.object(ESTIMATOR, "run_cli", side_effect=hardware):
                with self.assertRaisesRegex(ValueError, "invalid A6 ADC response"):
                    ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None)
                self.assertNotIn("@A7_HV_VREF", hardware.commands)

    def test_bad_bandgap_after_hv_is_reported_without_retry(self):
        hardware = FakeHardware()

        def bad_hv_bandgap(arguments):
            result = hardware(arguments)
            if arguments[-1] == "@A7_HV_VREF":
                result[0] = result[0].replace("VBG=225", "VBG=0")
            return result

        with mock.patch.object(ESTIMATOR, "run_cli", side_effect=bad_hv_bandgap):
            with self.assertRaisesRegex(ValueError, "invalid HV pulse response"):
                ESTIMATOR.collect_live(1023, {"A6": 1, "A7": 3}, None)
        self.assertEqual(hardware.commands.count("@A7_HV_VREF"), 1)
        self.assertEqual(hardware.commands[-2:], ["@UPDI_TEST_OFF", "@RECOVERY_STATUS"])

    def test_reference_log_uses_bandgap_without_fixed_reference(self):
        del self.settings["adc_reference_v"]
        self.write_config()
        log = self.directory / "reference.log"
        log.write_text("test SERIAL_RESPONSE OK A6 ADC=1020 VBG=232\n"
                       "test RESULT success\n", encoding="utf-8")
        result = self.run_tool("--log", str(log), "--details")
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("- ADC: 4.84 V", result.stdout)
        self.assertIn("VBG=232/1023", result.stdout)

    def test_live_requires_explicit_hv_confirmation(self):
        result = self.run_tool("--live")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("--confirm-hv-peak-verified", result.stderr)
        self.assertNotIn("Live collection:", result.stdout)

    def test_bad_codes_channels_and_configuration_fail_without_estimates(self):
        for reading in ("A6:bad:1024", "A5:missing:1", "A6:bad:-1"):
            result = self.run_tool("--reading", reading)
            with self.subTest(reading=reading):
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("ERROR:", result.stderr)
                self.assertNotIn("node=", result.stdout)
        self.settings["channels"]["A7"]["lower_ohms"] = 0
        self.write_config()
        result = self.run_tool("--reading", "A7:test:1")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("lower_ohms", result.stderr)

    def test_failed_or_incomplete_log_is_rejected(self):
        log = self.directory / "bad.log"
        for content in (
            "cli-test SERIAL_RESPONSE OK A6 ADC=512\ncli-test ERROR timeout\n",
            "cli-test SERIAL_RESPONSE OK A7 OFF=0 HV=200\ncli-test RESULT success\n",
        ):
            log.write_text(content, encoding="utf-8")
            result = self.run_tool("--log", str(log))
            with self.subTest(content=content):
                self.assertNotEqual(result.returncode, 0)
                self.assertIn("ERROR:", result.stderr)
                self.assertNotIn("node=", result.stdout)


if __name__ == "__main__":
    unittest.main()
