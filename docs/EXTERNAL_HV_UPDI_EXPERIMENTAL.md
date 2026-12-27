# Experimental external-HV UPDI firmware

This is a separate, unverified ATmega328P firmware variant based on the
strict-source master. It does not change the verified source or archived HEX.
It maps the user's reported D2/D3/D7 controls, but the switch circuit and
timing remain unverified on hardware.

## Configurable ADC voltage estimates

[`tools/updi-voltage-config.json`](../tools/updi-voltage-config.json) holds
the ADC resolution and each channel's direct connection or divider resistors.
`adc_reference_v` is used only for offline readings without a bandgap sample;
it is the Nano ADC reference, not necessarily the target supply. Live readings
instead estimate the Nano ADC reference from its internal bandgap. For a
divider, `upper_ohms` connects
the measured node to the ADC input and `lower_ohms` connects the ADC input to
ground. The current file records a direct A6 VDD connection and the reported
96 kOhm / 9.96 kOhm A7 divider; update it if the actual wiring differs. The
D2 and HV safety resistors are not ADC divider parameters.

The reported level-shifted D2 switch connects when HIGH and isolates when
LOW. The separately gated `--sense-bandgap-d2-high` image implements this
polarity, and `"d2_active_high": true` makes the live calculator require
that image's identification before changing a switch or issuing a pulse.
The previously installed `--sense-bandgap` image instead assumes D2 LOW
connects; do not use it with the new switch. GPIO status is not proof of
physical isolation, including during reset or bootloader upload.

The user reports a 12 V Zener from UPDI to ground, a 1 kOhm resistor in each
of the D2 and D3 paths, and no separate A7 protection. The Zener's actual
clamping waveform has not been verified. With the current configured divider,
an ideal 12 V UPDI level gives about 1.13 V at A7. The earlier 165 kOhm /
122 kOhm configuration instead gives about 5.10 V at A7 for 12 V at UPDI,
potentially exceeding Nano AVCC and its input limits. A configuration value
does not change the physical divider; independently verify the actual wiring
and protection, including transients and power-off conditions.

The user reports two source-to-source AO3401 PMOS devices per switch, with
gates driven by individual 2N7000 level shifters. Reported drain pull-ups are
10 kOhm on D2 and 2.2 kOhm on D3, with 1 kOhm from each 2N7000 source to
ground and 2.2 kOhm gate pull-downs. The user reports D2 and D3 pull-downs
hold the switches off during Nano reset; this has not been measured. Before
further HV operation, independently verify reset states, actual HV peak and
timing, and A7 input protection. The 1 kOhm path resistors and Zener alone do
not establish those conditions.

On 2026-12-27 the D2-active-high image was installed on the Nano and 24,014
flash bytes were read-verified. `@VOLTAGE_HW` identified D2 as active-high;
`@RECOVERY_STATUS` reported `D2=0 D3=0 D7=0 HV=0 STEP=0`. These are commanded
states, not electrical measurements. No HV pulse was requested during the
upload or these checks.

Later user-provided live results with the 96 kOhm / 9.96 kOhm configuration
reported UPDI high/low of 5.07-5.12 V / 0.75-0.80 V and HV high/low of
11.50-11.65 V / 0.20-0.25 V. A separate run using nominal 100 kOhm /
10 kOhm values reported 5.19-5.25 V / 0.78-0.83 V and 11.89-12.15 V /
0.21-0.26 V, respectively. Their divider gains differ by about 3.4%; the
physical wiring between runs is not established by the configuration files.
The user also described a run without a 12 V pulse using 1 Ohm / 122 kOhm parameters:
UPDI high/low was 4.52-4.55 V / 0.02 V. A 1 Ohm upper resistor is effectively
a direct connection and is not suitable for an A7 input exposed to HV. The
live command nevertheless requests five HV switch activations even if the
external HV supply is absent. None of these estimates establishes an HV pulse
peak, width, safe isolation, or successful target programming. Some later A6
readings were at full scale, so VDD could not be established from those samples.

Without `--live` the calculator is offline: it never changes power, drives
pins, pulses HV, or collects samples. Provide recorded ADC values in a JSON
readings file, on the command line, or via successful A6/A7 result logs:

```sh
python3 tools/andruino-voltage-estimate \
  --config tools/updi-voltage-config.json \
  --readings-file tools/updi-voltage-readings.example.json

python3 tools/andruino-voltage-estimate \
  --config tools/updi-voltage-config.json \
  --readings-file tools/updi-voltage-readings.range-example.json

python3 tools/andruino-voltage-estimate \
  --config tools/updi-voltage-config.json \
  --reading A6:VDD:1021 --reading A7:UPDI_HIGH:298

python3 tools/andruino-voltage-estimate \
  --config tools/updi-voltage-config.json \
  --log /sdcard/Download/AndruinoFlash/cli-agent-param-a7-high.log
```

The example readings files are timestamped snapshots, not live measurements;
copy or edit them and update `captured_at` when recording new values. Set `adc`
to an integer for one sample, or an array of integers for repeated samples
taken under the same conditions. Repeated readings with the same source,
channel and label are grouped; different files and logs remain separate.
Labels ending in ` high` and ` low` are presented together when their source,
channel and preceding text match. Multiple samples are shown as observed
minimum-maximum ranges, not uncertainty or safety bounds. Add `--details` to
show each ADC code and input voltage. The
calculator warns at the ADC rails and near full scale, rejects invalid data,
and handles the `OFF`, `PRE`, `HV`, `EARLY`, and `POST` fields of a saved HV
diagnostic log. Divider results assume negligible ADC/divider loading; the
A7 divider's high source impedance and ADC acquisition time can affect the
result. Reference and resistor tolerances also affect accuracy. In particular,
one HV sample cannot establish the peak, pulse width, timing, or safety.

For live collection on Termux with the reported level-shifted D2 wiring, use
the separately hash-gated `--sense-bandgap-d2-high` diagnostic firmware.
Only after the reset-state and electrical checks above have passed, run:

```sh
python3 tools/andruino-voltage-estimate \
  --config tools/updi-voltage-config.json \
  --live --confirm-hv-peak-verified
```

Each successful run measures VDD and driven UPDI high/low five times, then
power-cycles the target and pulses HV five times. Each pulse provides one HV
sample and a subsequent steady UPDI idle sample. Every reading is paired
with a raw internal-bandgap ADC code. The calculator estimates Nano AVCC
from the nominal 1.1 V bandgap and that code; it does not use
`adc_reference_v` for those readings. The bandgap value and ADC have
device-specific tolerances, so these are uncalibrated estimates, not exact
voltages. `--details` shows each raw bandgap code and estimated AVCC.
The firmware measures the bandgap before each steady reading and after each
HV pulse; the latter is not a simultaneous measurement of AVCC during HV.
It uses the adjacent `andruino-flash` CLI and requires exactly one supported
USB adapter unless
`--usb-device /dev/bus/usb/BBB/DDD` selects one. Do not run other operations
on the adapter concurrently. The final commanded state is HV off, D6 isolated,
and target power on; on error the tool attempts isolation and reports failure
if it cannot confirm the state. Estimated HV values outside the 11.5-12.5 V
ensured-detection range and readings at/near an ADC rail are reported with
warnings but do not stop the sequence; reference, divider, and acquisition
errors can affect the estimates. The readings cannot prove the true peak is
safe or replace independent waveform verification. Communication or
safety-state errors stop the sequence, and an incomplete run exits with an
error rather than presenting five-sample ranges.

The installed earlier `jtag2updi-sense-vref.ino.hex` diagnostic has a
read-verified SHA-256 of
`1c7dbd54287a3b9203509b2c3a43bd6a608a87f6ad29cba4c90cc12f943e4af0`;
its corresponding source changes were not retained after the interrupted
session. The new separately built `jtag2updi-sense-bandgap.ino.hex` is not
claimed to be the same image. Both expose the reference-reading protocol.

On 2026-12-27 the new bandgap image was installed on the Nano and 23,946
flash bytes were read-verified. A requested live run then collected five
samples per level, including five HV pulses. With a nominal 1.1 V bandgap,
the Nano AVCC estimate was 4.85 V; target VDD was 4.84 V, UPDI driven
high/low was 3.38-3.39 V / 0.07-0.08 V, and HV sample/idle was
9.64-9.67 V / 0.08 V. These are uncalibrated estimates, not measured peaks
or proof of target programming. VBG was 232/1023 throughout. The final
status reported `D2=1 D3=0 D7=0 HV=0`, commanding target power on, D6
isolated, and HV off. Logs use the prefix
`/sdcard/Download/AndruinoFlash/cli-agent-bandgap-live-c6a147399e2a-`.

On 2026-12-27 around 09:51 UTC, five readings with HV off were A6 1020
each for VDD, A7 300 each for UPDI driven high, and A7 1, 2, 1, 2, 2
for UPDI driven low. Each reported ADC reading is itself a firmware average.
They are recorded in the range example; no five-pulse HV series was taken.
HV low means the steady UPDI idle level after the pulse, not the early
release or immediate post-pulse sample.

On 2026-12-27 the user confirmed the configured reference and divider values
and authorized two diagnostic pulses. The first, at 09:57:57 UTC, returned
`OFF=1 PRE=1 HV=875 EARLY=51 POST=10`. Under the configured values the HV
sample estimates 12.83 V; a separate steady A7 reading at 09:58:14 returned
3, or 0.04 V. They are saved in
[`updi-voltage-readings.hv-sample.json`](../tools/updi-voltage-readings.hv-sample.json).
The second pulse was not run: the single estimated HV sample was close to the
RESET pin's 13 V absolute maximum, and cannot rule out a higher transient
peak. Verify the pulse peak and keep it within the specified limits before
further HV operation. Final status was `D2=1 D3=0 D7=0 HV=0`, commanding
target power on, D6 isolated, and HV off. No target writes were attempted.

On 2026-12-27 around 09:34 UTC, new non-HV readings were A6 1021/1023 with
target power commanded on; A7 was 0 isolated, 298 with D6 driven high, 0 with
D6 driven low, and 0 with D6 connected at high impedance. Under the initial
configuration these estimate approximately 4.99 V VDD, 0 V isolated UPDI,
4.37 V driven high, and 0 V driven low/high-impedance. The final status was
`D2=1 D3=0 D7=0 HV=0`, commanding target power on, D6 isolated, and HV off.

The user then approved one isolated HV diagnostic pulse, which power-cycled
the target. A7 returned `OFF=0 PRE=1 HV=857 EARLY=39 POST=11`: approximately
0 V, 0.015 V, 12.57 V, 0.57 V, and 0.16 V respectively under the same
assumptions. The nominal HV sample is above the datasheet's 12.5 V upper
bound for ensured HV-reset detection; uncertain reference and divider values
mean it does not prove the actual peak or a specification violation. Verify
the reference and divider values before further HV tests. Afterward A6 read
1021/1023 and A7 1/1023; status was `D2=1 D3=0 D7=0 HV=0`. No target erase,
fuse write, or flash was attempted. The sample is recorded in
`/sdcard/Download/AndruinoFlash/cli-agent-param-hv-pulse.log`.

## UPDI loading and BREAK ordering (2026-12-27)

At the user's request, a no-HV test compared the target UPDI node with D6
isolated, D6 connected as a high-impedance input, and D6 driven high through
the data switch. A6 read 1017/1023 both before and during the high drive.
A7 read 3/1023 isolated, 4/1023 connected with D6 high impedance, and
260/1023 driven high. With the previously reported 1/3 A7 divider and an
assumed 5.0 V ADC reference these are approximately 0.04 V, 0.06 V, and
3.81 V at UPDI. The low level therefore does not require D6 to be actively
driving low. These measurements do not distinguish a floating pin, target
output, HV-branch loading, wiring, or other causes. They do not measure
Nano D6 voltage, PA0 directly, or leakage of an individual component.

The user's proposed sequence sends a double BREAK then SYNCH within 10 ms of
HV release. The existing recovery implementation instead sends the first
SYNCH and NVMPROG key after the short enable trigger and 521 us delay;
`set_device_descriptor()` subsequently sends two BREAKs before the next
instruction's SYNCH. Each software BREAK commands 22.528 ms low and 2.048 ms
high, so the pair alone takes approximately 49.152 ms on the Nano, not under
10 ms. Those are commanded timings, not measured target waveforms.

The locally consulted ATtiny1614 datasheet DS40002204A, section 33.3.1.2.1,
recommends 24.60 ms per BREAK for an unknown/default 4 MHz UPDI clock, and
section 33.3.2.1.3 describes the enable trigger, first SYNCH and NVMPROG key.
Section 33.3.2.2.1 describes a 16.4 ms startup timeout at a 4 MHz UPDI clock
after the target releases the pin; figure 33-6 shows a 200 us-14 ms debugger
high-impedance interval. The local datasheet text does not identify a 65 ms
HV override timeout. Timing assumptions and exact target behavior remain
unverified; shortening both BREAKs below the recommended unknown-state duration
is not established to work.

No HV pulse, erase, fuse write, or target flash was attempted in this loading
test. Final status was `D2=1 D3=0 D7=0 HV=0`, commanding target power on and
both paths isolated. The first status request timed out; a retry succeeded.
Logs include
`/sdcard/Download/AndruinoFlash/cli-agent-loading-isolated.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-loading-hiz-connected.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-loading-driven.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-loading-final-status-retry.log`.

## Same-session timing and state investigation (2026-12-27)

The user asked whether fuse reset and flashing need to follow the HV pulse
within a short window. Datasheet section 33.3.2.1.3 says an HV override of
the RESET pin persists until a power-on reset; it does not prescribe a short
deadline for completing fuse writes or flashing. Figure 33-6 does specify a
200 us-14 ms debugger high-impedance interval before the initial SYNCH, and
programming requires a successful UPDI enable and NVM programming mode.

The experimental recovery path commands the HV pulse, trigger, 521 us
high-impedance wait and SYNCH/NVMPROG key before returning to AVRDUDE's
descriptor and initialization, all in one Nano recovery session. Actual
target-side timing is unmeasured, and the app resets the Nano only after
the AVRDUDE attempt; that reset may interrupt target power.

A further no-write, 57600-baud target-link HV signature attempt with verbose
logging returned JTAG response bytes `a5 00` at the reset command. The first
byte is `RSP_ILLEGAL_MCU_STATE`; the second is the Nano firmware's masked
system-status value, with its NVMPROG bit clear. This is not proof that the
target actually supplied a valid zero: the receiver does not validate parity
or framing, and the isolated UPDI idle level was near zero in prior readings.
There was no verified target signature and no erase, fuse write or application
flash write. The A6 diagnostic image was restored and read-verified; final
status was `D2=1 D3=0 D7=0 HV=0`, with A6 1021/1023 and A7 2/1023.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-window-verbose-signature.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-window-a6-restore.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-window-final-status.log`.

## Replacement voltage checks before HV recovery (2026-12-27)

At the user's request, the following steady ADC readings were taken before
another HV-assisted signature attempt. Estimates assume A6 is directly
connected to target VDD, the reported A7 divider is 1/3, and the Nano ADC
reference is 5.0 V. None of these assumptions is independently calibrated.

| Condition | ADC reading | Nominal estimate |
|---|---:|---:|
| VDD commanded on, A6 | 1018/1023 | 4.98 V |
| VDD commanded off, A6 | 0/1023 | 0 V |
| UPDI isolated, A7 | 1/1023 | 0.015 V |
| D6 driven high through D2, A7 | 258/1023 | 3.78 V |
| D6 driven low through D2, A7 | 0/1023 | 0 V |

Target power was restored; A6 read 1020/1023. An isolated
`@A7_HV_PULSE` test power-cycled the target and returned
`OFF=0 PRE=0 HV=839 EARLY=34 POST=2`. Under the same assumptions, these
correspond to approximately 0 V, 0 V, 12.30 V, 0.50 V, and 0.03 V.
The HV reading is one sample during the commanded pulse, not a measured
peak, pulse width, or full waveform. The early reading does not establish
voltage at the programming sequence's D2-connect instant. A6 was not sampled
during the HV pulse. The very low isolated UPDI idle level is unexplained and
the results do not prove a successful target response or safe isolation.

The separately verified 225000-baud target-link timing image then attempted
an HV-assisted signature read; AVRDUDE failed during initialization with
`RSP_ILLEGAL_MCU_STATE`. The 57600-baud variant had already failed on this
replacement in the preceding attempt. No target erase, fuse write, or blink
flash was attempted because target identification did not succeed. The
`--sense-a6` image was restored and read-verified. Final state was
`D2=1 D3=0 D7=0 HV=0`, with A6 1017/1023 and A7 1/1023.

Logs include
`/sdcard/Download/AndruinoFlash/cli-agent-characterize-hv-pulse.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-characterize-default-hv-signature.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-characterize-a6-restore.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-characterize-final-status.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-characterize-final-a6.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-characterize-final-a7.log`.

## Replacement ATtiny and A6 supply feedback (2026-12-27)

The user replaced the target with a previously programmed ATtiny1614 and
reported that A6 senses its VDD. The Nano adapter was rediscovered at
`/dev/bus/usb/001/042`. A no-HV descriptor diagnostic attempted a signature
read but AVRDUDE failed during initialization with `RSP_ILLEGAL_MCU_STATE`;
the diagnostic's terminal `RESULT success` only reports completion of the
descriptor diagnostic, not a successful signature read.

With D6 isolated, A7 read 1/1023, compared with about 302/1023 for the
previous target. With D6 driven high through D2, A7 read 258/1023, or about
3.78 V at UPDI assuming a 5 V ADC reference and the previously reported 1/3
divider; driven low it read 0/1023. This is a steady-level observation, not
a measurement of the target's UPDI waveform or proof of the cause.

A separately hash-gated `--sense-a6` firmware was built, installed, and
read-verified. With D7 commanded on, `@A6_READ` returned 1020/1023 twice.
If A6 is directly connected to VDD and the ADC reference is 5.0 V, this is
about 4.99 V; reference accuracy, wiring, and possible ADC saturation have
not been independently verified. A7 still read 1/1023.

With the previously approved experimental HV timing, a 57600-baud target-link
signature attempt also failed during initialization with
`RSP_ILLEGAL_MCU_STATE`. No valid target identity was obtained; no erase,
fuse write, or target application-flash write was attempted on the
replacement. The `--sense-a6` image was reinstalled and read-verified.
Final status was `D2=1 D3=0 D7=0 HV=0`, commanding target power on, HV off,
and D6 isolated; final readings were A6 1020/1023 and A7 0/1023.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-replacement-normal-signature.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-replacement-hv-signature.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-replacement-a6-restore.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-replacement-final-status.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-replacement-final-a6.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-replacement-final-a7.log`.

## Datasheet-inspired trigger retry (2026-12-27)

With the user's approval, two separate Nano images removed the existing
20 us actively driven-high interval before the UPDI enable trigger. They
command a 200 us HV pulse, retain the previous 10 us delay from the HV-off
command to data-path connection, drive D6 low, then release it and wait 521 us
before the first key. Interrupts are disabled around the sequence. AVR
disassembly indicates a roughly 0.69 us D6 low pulse at 16 MHz; these are
commanded timings, not measurements at the target. Figure 33-6 of the
ATtiny1614 datasheet specifies a 0.2-1 us debugger low and a 200 us-14 ms
subsequent high-impedance interval, but neither the physical HV release nor
the target-side trigger timing has been measured. The implementation uses a
fixed wait rather than polling the target's handshake. Datasheet compliance,
safe switch isolation and successful HV override are therefore not proven.

The 225000-baud target-link image was installed and read-verified; its
HV-assisted signature attempt failed during initialization with
`RSP_NO_TARGET_POWER`. The independently installed and read-verified
57600-baud target-link image failed at the same point. This response is not a
physical VDD measurement. Neither attempt obtained a signature or attempted a
target erase, fuse write, or application flash write. The outcome of the
earlier erase attempt remains unknown.

The previous `--sense-a7-release` image was restored and read-verified. Final
`@RECOVERY_STATUS` returned `D2=1 D3=0 D7=0 HV=0`, commanding D6 isolated,
HV off and target power on. `@A7_READ` returned 302/1023, approximately
4.43 V at UPDI with a nominal 5 V ADC reference and 1/3 divider; it does not
measure VDD. Nano resets during image changes may briefly interrupt target
power.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-timing-225k-hv-signature.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-timing-57600-hv-signature.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-timing-restore-nano.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-timing-final-status.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-timing-final-a7.log`.

## HV recovery retry with 5 kOhm data resistor (2026-12-27)

Following the user's request to retry recovery with the reported 5 kOhm D2
data resistor and 0.5 kOhm D3/HV resistor, an HV-assisted signature probe
using the installed 57600-baud target-link diagnostic firmware failed during
target initialization with `RSP_NO_TARGET_POWER`. That AVRDUDE response is a
protocol error, not a physical VDD measurement.

One previously authorized direct chip-erase-and-reset sequence was then sent
without requiring a signature first. It returned
`ERR ERASE STATUS NO RESPONSE; OUTCOME UNKNOWN`. The sequence may have
erased target flash and possibly EEPROM; its outcome is not established.
An HV-assisted signature probe after that attempt also failed with
`RSP_NO_TARGET_POWER`. No valid signature was obtained, and no target fuse
or application-flash write was attempted.

Final `@RECOVERY_STATUS` reported `D2=1 D3=0 D7=0 HV=0`, commanding D6
isolated, HV off and target power on. Final `@A7_READ` returned 303/1023,
approximately 4.44 V at UPDI assuming the reported 1/3 divider and a 5.0 V
ADC reference. Neither result measures target VDD. The improved steady low
level did not by itself establish reliable UPDI communication.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-5k-hv-signature-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-direct-erase-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-post-erase-signature-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-recovery-final-status-20261227.log`,
and `/sdcard/Download/AndruinoFlash/cli-agent-5k-recovery-final-a7-20261227.log`.

## A7 levels after data-resistor change (2026-12-27)

The user reported replacing the 10 kOhm D2 data-path series resistor with
5 kOhm and confirmed that the 0.5 kOhm D3/HV series resistor remains fitted.
Using the installed `--sense-a7-release` diagnostic, steady data-path
measurements with HV off were 336/1023 with D6 high and 74/1023, then
73/1023, with D6 low. The test then isolated D6. These correspond to about
4.93 V high and 1.07-1.09 V low using the same nominal 5.0 V ADC reference
and reported 1/3 divider as below. The earlier low reading was 99/1023
(about 1.45 V) under the earlier reported setup; the lower new reading is
promising but does not establish UPDI communication or the exact cause.

One pulse-only test, with D2 isolated, returned
`OFF=0 PRE=302 HV=820 EARLY=353 POST=302`: approximately 0 V, 4.43 V,
12.02 V, 5.18 V, and 4.43 V under those same assumptions. The HV result is
one sample during the pulse, not a waveform or a peak measurement. The early
sample is after HV release with D2 isolated and does not establish the voltage
at the normal programming path's D2-connect instant. A7 does not measure
target VDD. Neither erase, fuse write nor target flash was attempted. Final
status reported `D2=1 D3=0 D7=0 HV=0`, commanding target power on and HV off.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-5k-a7-high-read-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-a7-low-read-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-a7-low-confirm-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-a7-data-off-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-5k-a7-hv-20261227.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-5k-a7-final-status-20261227.log`.

## A7 data-path and HV-release diagnosis (2026-12-27)

The user requested further diagnosis using A7. With the target connected and
HV off, the existing manual UPDI test drove Nano D6 high and low through D2.
A7 averaged 332/1023 when D6 was commanded high, and 99/1023 when D6 was
commanded low. Two further low readings were both 99; status during that
test reported `D2=0 D3=0 D7=0 HV=0`. `@UPDI_TEST_OFF` then isolated D6.
These are steady levels, not UPDI bit or edge measurements.

Assuming a 5.0 V Nano ADC reference and the user's stated 1/3 divider, the
readings correspond to approximately 4.87 V high and 1.45 V low on UPDI.
The [ATtiny1614 datasheet](https://ww1.microchip.com/downloads/aemDocuments/documents/MCU08/ProductDocuments/DataSheets/ATtiny1614-16-17-DataSheet-DS40002204A.pdf)
table 36-16 gives a maximum I/O low level of 0.3 x target VDD, including
RESET as I/O: 1.50 V if target VDD is 5.0 V. This is a useful comparison,
not proof that the dedicated UPDI receiver uses the identical threshold.
Target VDD, the Nano reference, and divider accuracy are unverified, so the
actual low-level margin is unknown. A marginal low signal is a plausible
contributor to failed communication, not a confirmed root cause. The last
reported data-path series resistance was 20 kOhm; its contribution and
the loading from other connected circuitry have not been independently
isolated. Changing this resistance without understanding the HV isolation
could expose the Nano to unsafe voltage.

The separate `--sense-a7-release` Nano variant adds a second ADC conversion
immediately after the commanded HV pulse, with D2 isolated throughout. It
starts that conversion after the first pulse conversion is read, so its
sample occurs roughly tens of microseconds after the D3-off command, with
uncertainty from software and ADC clock alignment. One pulse-only test
returned `OFF=1 PRE=302 HV=823 EARLY=349 POST=302`. On the same nominal
assumptions these are about 0.01 V, 4.43 V, 12.07 V, 5.12 V, and 4.43 V
respectively. The early sample suggests the isolated node had largely fallen
by that sampling instant, but it does not establish the voltage at the
firmware's 10 us D2-connect point, the full fall waveform, or what happens
with D2 connected. The high-impedance divider and ADC acquisition time can
also affect transient readings.

The release image SHA-256 is
`f118dca03c66468f46eb13a8dd17a34c223e1a3cde4e58b20a039285f0fa4e5f`.
It reproduced twice and all 23,084 bytes were installed and verified on
the Nano. These diagnostics sent no erase, fuse, or target-flash writes.
Final status reported `D2=1 D3=0 D7=0 HV=0`: D6 isolated, HV commanded off,
and target power commanded on, not a physical VDD measurement.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-a7-data-idle-read-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-data-low-read-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-data-recheck-status-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-data-recheck-value-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-data-recheck-value2-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-data-recheck-off-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-release-install-20261227.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-release-pulse-20261227.log`,
and `/sdcard/Download/AndruinoFlash/cli-agent-a7-release-status-20261227.log`.

## A7 UPDI feedback (2026-12-26)

The user connected the target UPDI node to Nano A7 through a reported
200 kOhm / 100 kOhm divider, with a stated A7-to-UPDI ratio of 1/3. A
separately gated diagnostic Nano image reads A7 and can sample one timed HV
pulse without sending UPDI keys, erase commands, or target writes. It retains
the 57600-baud UPDI and power-on-default policy. Installing this image resets
the Nano and can briefly turn target power off.

The first diagnostic image (SHA-256
`d04164abdbbf144e9ab8257e3aeb679277bed9144649339a7a19bd5eb1817951`)
was installed and verified. With HV off, 16 A7 samples averaged 302/1023.
One pulse-only diagnostic reported the following ADC codes:

| Sampling stage | A7 ADC | Estimated UPDI voltage |
|---|---:|---:|
| Near end of commanded target power-off interval | 0 | ~0 V |
| Shortly before commanded HV pulse | 303 | ~4.44 V |
| During the pulse | 822 | ~12.05 V |
| About 200 us after HV off | 302 | ~4.43 V |

These estimates assume exactly 5.0 V ADC reference and the stated 1/3
divider: `UPDI volts = ADC * 15 / 1023`. Neither the Nano supply/reference
nor the resistor ratio was independently measured. The divider has about
66.7 kOhm Thevenin resistance and the ADC's finite acquisition time can affect
accuracy, especially during transitions. A7 is not a VDD measurement: the
zero reading during the commanded power-off interval does not independently
prove that target VDD fell to zero.

The firmware starts the pulse ADC conversion about 80 us after commanding D3
on; sampling occurs shortly after that, subject to ADC clock alignment and
software overhead. It commands D3 off after roughly 200 us, before reading
the conversion result. This single sample indicates that the divided UPDI
node reached a high level at the sampling instant; it does not establish
actual pulse width, edge shape, peak, overshoot, power-on-reset timing, or
successful UPDI communication.

After this test the diagnostic was rebuilt to clear pending manual-recovery
state and disable HV even if the ADC is unavailable. The final image SHA-256
is `913a5565c888441aecaf5dd7d9adad3547feb79a75413132ea480caf4d27d915`;
it was installed and all 22,986 bytes were verified. A subsequent steady A7
read was again 302; final status was `D2=1 D3=0 D7=0 HV=0`, meaning target
power commanded on and HV commanded off. No second diagnostic pulse was run
after the firmware update.

The raw commands are `@A7_READ` (steady 16-sample average) and
`@A7_HV_PULSE` (power-cycle and one HV pulse, no target writes). The latter
is an active HV operation, not a passive read; never leave the HV output
continuously enabled with the target connected. The A7 input must remain
within the Nano's supply/input limits, including when the Nano is unpowered.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-a7-nano-install-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-idle-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-hv-sample-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-final-install-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-a7-final-read-20261226.log`, and
`/sdcard/Download/AndruinoFlash/cli-agent-a7-final2-status-20261226.log`.

## Slower target-link recovery attempt (2026-12-26)

At the user's request to restore flashability and program `BlinkAllPins`, a
separately hash-pinned Nano variant was built with `UPDI_BAUD=57600`, below
the previously tried 115200 and 225000 rates. This is the Nano-to-target UPDI
rate, not the 19200-baud Android-to-Nano host rate. It keeps the power-on
default and uses the same 2 ms power-on delay and 200 us commanded HV pulse
as the previous 115200-baud recovery variant.

The image SHA-256 is
`3db93d2593388f8f436f528b86bd2021122eaa01081a17040c6b87cc79412702`.
Two builds reproduced it and AVRDUDE installed and verified all 22,426
bytes on the Nano. An HV-assisted signature probe failed with
`RSP_ILLEGAL_MCU_STATE`. One user-authorized direct chip-erase attempt at
57600 reported `OK ERASE SEQUENCE ACKNOWLEDGED; VERIFY TARGET`; a subsequent
HV-assisted signature probe again failed with `RSP_ILLEGAL_MCU_STATE`. The
erase outcome remains unknown: the software receiver does not validate parity
or framing, and the acknowledgment alone does not establish a genuine target
response. No target fuse or application-flash write was attempted.

Final `@RECOVERY_STATUS` reported `D2=1 D3=0 D7=0 HV=0 STEP=10`: HV
commanded off and target power commanded on, not a voltage measurement. The
target-side power and HV waveforms remain unverified. Further recovery needs
evidence distinguishing the target, pulse/power timing, and UPDI link; do not
repeat erase or HV operations solely because the outcome is unknown.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-nano-57600-install-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-57600-hv-signature-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-57600-force-erase-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-57600-post-erase-signature-20261226.log`,
and `/sdcard/Download/AndruinoFlash/cli-agent-57600-final-status-20261226.log`.

## Target power on by default (2026-12-26)

The user requested that D7 keep the ATtiny powered by default and that it be
cycled only when necessary. The separately gated `--power-on-115k` Nano build
starts with D7 commanded LOW (target power on), D3 LOW (HV off), and D2
disconnected. It retains the 115200-baud direct-recovery functions. HV
activation still power-cycles the target; after a recovery session the
firmware only requests an additional cycle if a fuse or lock write was
issued. Explicit power-off commands still work. An erase-error response
isolates the signals but does not intentionally turn target power off.

The Nano cannot guarantee uninterrupted target power during its own reset:
the reported D7 pull-up turns target power off while the Nano pin is
high-impedance. The current Android service resets the Nano after AVRDUDE, so
that reset can cycle target power even when the firmware itself does not
request a cycle. Software status reports GPIO state, not measured VDD.

The image SHA-256 is
`56566262faac2bd25c2c6863faa6577ff46b97af6219b1e96dae2ccddf95216e`.
It reproduced twice and was installed and verified on the Nano. Final
`@RECOVERY_STATUS` reported `D2=1 D3=0 D7=0 HV=0 STEP=10`: target power
commanded on, HV disarmed. The no-HV and HV-assisted signature attempts
both failed with `RSP_ILLEGAL_MCU_STATE`; neither obtained a signature.
Therefore no ATtiny erase, fuse write or flash write was attempted in this
test. The requested `BlinkAllPins` sketch was rebuilt with the repository's
ATtiny1614 profile and matches the existing HEX, SHA-256
`2f045c2020a1400c1cd66f34be9ec3cad7306449f37b3facf1b17585d02c23d1`.
It has not been flashed or hardware-verified on this target.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-nano-power-default-install-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-power-default-signature-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-power-default-hv-signature-20261226.log`,
and `/sdcard/Download/AndruinoFlash/cli-agent-power-default-final-20261226.log`.

## Direct erase and reset without key-status prerequisite (2026-12-26)

To try to restore normal flashability of the connected target, two explicitly
gated Nano variants issue the chip-erase key and reset without first requiring
a signature or a key-status reply. Both command target power on, wait 2 ms,
pulse HV for 200 us, wait 10 us and then run the UPDI enable/erase sequence.
These are GPIO timings; the target-side voltage and timing remain unmeasured.
The first uses UPDI at 225000 baud; the second uses 115200 baud as in the
referenced unbricker. Their pinned SHA-256 values are respectively
`2688f428dbf3503a0c05e8d3522b51267cf4f435450cad6529dd3cfe6c2b8d9d`
and `9dc7078eead25a848b0fe1ff5663101713fe264bb39daaa3b0e528d1a865a1e9`.
Each was reproduced twice and installed and verified on the Nano.

The 225000-baud attempt returned `ERR ERASE STATUS TIMEOUT; OUTCOME UNKNOWN`;
an HV-assisted signature read then failed with `RSP_NO_TARGET_POWER`, which is
a protocol error and not a measurement of VDD. The 115200-baud erase command
returned `OK ERASE SEQUENCE ACKNOWLEDGED; VERIFY TARGET`, but a following
signature operation returned `C5 C5 C5`, not the expected `1E 94 22`. The
no-HV descriptor diagnostic logged `RESULT success` because its descriptor
test completed, despite AVRDUDE rejecting that signature; this is **not**
successful target identification. A subsequent HV-assisted signature read
failed with `RSP_ILLEGAL_MCU_STATE`.

The erase outcome and cause of the wrong signature remain unknown; the
software receiver does not validate parity or framing. No target fuse or
application-flash write was attempted. Final firmware status was
`D2=1 D3=0 D7=1 HV=0 STEP=10`, not a physical voltage measurement. The
115200-baud Nano firmware remains installed. Do not write fuses or report
the chip as recovered based on these results.

Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-force-erase-attempt-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-force-erase-post-signature-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-force-115-erase-attempt-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-force-115-post-signature-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-force-115-hv-signature-20261226.log`,
and `/sdcard/Download/AndruinoFlash/cli-agent-force-115-final-status-20261226.log`.

## Direct HV chip-erase attempt (2026-12-26)

The user authorized attempting to erase the bricked target and restore its
factory settings before programming. The separate `--chip-erase` Nano build
adds `@HV_ERASE_CONFIRM` for a direct, destructive operation without a
signature prerequisite. It retains the 1 ms power-on delay, 700 us commanded
HV pulse and 49 ms post-pulse delay. After the UPDI enable handshake it sends
the chip-erase key first, disables contention detection, sends the NVM
programming key, checks the key-status bits, and only then requests reset and
polls system status. Timing and circuit behavior remain unverified at the
target. The output does not establish that any particular chip is attached.

The new source-built image SHA-256 is
`276ebc8d946a07130bfb47e4fa65f917755d3819a95acad7ea5b2eed17360355`.
It reproduced twice and the existing default and Dlloydev-only images
reproduced their previous hashes. A host simulation exercised key ordering,
missing or rejected key responses, polling limits, and incomplete status.
AVRDUDE installed and verified 22,080 bytes on the Nano. Its preceding
full-flash snapshot is
`/sdcard/Download/AndruinoFlash/cli-agent-nano-before-hv-erase-20261226.hex`
(SHA-256 `3abcca937f152ae6babc793481fd95ee2579b2ad62f2aab70219c4a79aaadfa4`);
as a full-flash read including the bootloader, it is not a verified
bootloader-based restore image.

One direct erase attempt returned
`ERR ERASE KEY NOT ACCEPTED; OUTCOME UNKNOWN`. The receiver does not validate
parity or framing, so the apparent key-status byte is not proof of an actual
target response. An erase key was sent, but reset and a successful erase were
not confirmed. No ATtiny fuse or flash write was attempted. The final
firmware-reported state was `D2=1 D3=0 D7=1 HV=0 STEP=10`; it is not a
voltage measurement. Logs:
`/sdcard/Download/AndruinoFlash/cli-agent-nano-hv-erase-install-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-hv-erase-attempt-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-hv-erase-final-status-20261226.log`.
Do not treat the chip as erased or factory-reset. Chip erase itself does not
restore fuse settings, and EEPROM preservation depends on configuration.

## Dlloydev timing live test (2026-12-26)

An optional, separately hash-pinned build changes the existing
descriptor-triggered experiment to wait 1 ms after power is commanded on,
then pulse D3 for 700 us and wait 49 ms after switching D3 off before
reconnecting D2. D6 is high impedance during this interval. This follows the
timing order of Dlloydev's Nano implementation but retains this project's
different external switch hardware; it is not a reproduction of the original
charge-pump circuit. See the [firmware build instructions](../andruino/uno/uno-jtag2updi-external-hv/README.md#dlloydev-timing-experiment).

The user confirmed D2 LOW connects data, D3 HIGH enables the HV branch, and
D7 LOW enables the only target VDD path. With no oscilloscope available, the
user authorized a live test based on the previous static multimeter readings;
the target-side pulse and power-cycle waveforms remain unverified.

The existing Nano flash was read to
`/sdcard/Download/AndruinoFlash/cli-agent-nano-before-dlloydev-20261226.hex`
(SHA-256 `086b59ca38bf7ad0042e20c875bba5dd0e15b05a2bfa1f653bf1ec51a18c6449`).
This full-flash read includes the bootloader; it is a snapshot, not an
automatically verified bootloader-based restore image. The separate strict
master image was also retained unchanged.

The Nano was programmed with the new image (SHA-256
`0eb791dbc75dca7583f8e32b4f8657a73c712318f328a953cc0500556db876c1`),
and AVRDUDE verified all 21,458 bytes. A single HV-assisted signature-only
probe armed the descriptor hook but failed at target initialization with
`RSP_ILLEGAL_MCU_STATE`. No signature was obtained, and no ATtiny erase, fuse
write or flash was requested. The final firmware-reported state was
`D2=1 D3=0 D7=1 HV=0 STEP=10`; this is not a voltage measurement. Logs are
`/sdcard/Download/AndruinoFlash/cli-agent-nano-dlloydev-install-20261226.log`,
`/sdcard/Download/AndruinoFlash/cli-agent-dlloydev-hv-signature-20261226.log`,
and `/sdcard/Download/AndruinoFlash/cli-agent-dlloydev-final-status-20261226.log`.
The result does not identify whether the target, pulse waveform, switch timing,
or UPDI communication caused the failure. Do not treat this as successful
recovery or proceed to a target write on its basis.

## Retry after resistor change (2026-12-26)

With the ATtiny removed, the user changed the reported D3-series resistor to
1 kOhm and D2-series resistor to 20 kOhm. At the UPDI socket, the user
measured 4.8 V in the static IDLE test, approximately 0 V in LOW, and
11.5 V in the static HV test. These measurements do not establish the pulse
waveform or the voltage with the target fitted.

After the user reinserted the ATtiny and confirmed the retry, Android's
bundled AVRDUDE completed JTAG2 sign-on and the descriptor command. The target
reset returned `RSP_ILLEGAL_MCU_STATE`; AVRDUDE reported initialization
failure before signature, erase, fuse writes or flash. Post-operation status
was `D2=1 D3=0 D7=0 HV=0 STEP=10`; after the app reset the Nano, status was
`D2=1 D3=0 D7=1 HV=0 STEP=10`. These are firmware-reported states, not
measurements of target voltage.

## UPDI node static-level tests (2026-12-26)

With the ATtiny removed, `@UPDI_TEST_IDLE`, `@UPDI_TEST_LOW`, `@UPDI_TEST_HV`
and `@UPDI_TEST_OFF` select D6 high through D2, D6 low through D2, D3 on with
D2 disconnected and D6 high impedance, and both switches off with D6 high
impedance, respectively. Each transition turns D2 and D3 off before selecting
the requested state, cancels any pending HV recovery arm, and leaves D7
unchanged. These are steady levels for measurement, not timed recovery pulses;
HV stays on if an off command cannot be delivered. Do not reconnect the ATtiny
until `@UPDI_TEST_OFF` has been acknowledged and the node voltage has fallen
to a safe level. GPIO acknowledgements do not measure switch outputs.

Image SHA-256
`206fcc81f6f27e5b336c06c707729a4cb231c079f1265ab34dd40861d58a9e1c`
was flashed to the Nano and AVRDUDE verified 21,454 bytes. The IDLE, LOW and
OFF commands returned their expected acknowledgements. The HV test command
was not run during installation. Final status was
`D2=1 D3=0 D7=1 HV=0 STEP=0`.

## Manual switch tests (2026-12-26)

The experimental master now accepts `@D2_ON`, `@D2_OFF`, `@D3_ON`, `@D3_OFF`,
`@D7_ON` and `@D7_OFF` as independent switch controls. These commands cancel
any pending HV recovery arm. D2 and D7 are active low; D3 is active high.
`@D3_ON` stays on until `@D3_OFF`, a Nano reset, or another command that
disables HV: it is not a timed HV pulse.
Use it only with the ATtiny and other vulnerable circuitry disconnected and
turn it off before reconnecting them. GPIO status is not a measurement of the
switch output.

The Nano was flashed with image SHA-256
`db5aeb7462f0d87a012650ad76d9decd4ee06777d009fa51f6baa3a2be4b33f7`;
AVRDUDE verified all 21,006 bytes. With the breadboard disconnected, all six
commands reported their expected GPIO levels. D2 and D7 were also checked
together, and a manual command was confirmed to cancel `@HV_ARM`. The final
status was `D2=1 D3=0 D7=1 HV=0 STEP=0`. These checks did not verify the
physical switch outputs.

## RAM fix and integrated attempt (2026-12-26)

The previous `907436...` image allocated 2,976 bytes of static RAM on the
ATmega328P, which has only 2,048 bytes. Its status and command behavior cannot
be relied upon. Moving fixed strings into program memory reduced static RAM
to 1,154 bytes. The builder now rejects images above 1,280 bytes of static
RAM, reserving at least 768 bytes for stack and heap; this limit alone does not
prove worst-case stack safety. The new source image SHA-256 is
`987d6ce983b569b9c6ca17f56599f5af201b641cbf2ae9c66a19099f4f764f25`.
AVRDUDE wrote and verified all 20,822 bytes on the Nano.

On the new image, `@HV_ARM` and `@HV_DISARM` returned their expected replies
and status changed from `HV=1` to `HV=0`. `@POWER_ON_NO_HV` and `@POWER_OFF`
reported D7=0 and D7=1 respectively, without arming HV. These are logic-level
reports, not measured target voltages.

The Android app's bundled AVRDUDE then performed JTAG2 sign-on and received
the descriptor response after the armed recovery hook. AVRDUDE failed at reset
with `RSP_ILLEGAL_MCU_STATE` before target signature, erase, fuse writes or
flash. Post-operation status was `D2=1 D3=0 D7=0 HV=0 STEP=10`; after the app
reset the Nano, status was `D2=1 D3=0 D7=1 HV=0 STEP=10`. These software
indications do not independently verify the HV waveform or target supply.
The target-side pulse amplitude, pulse width and UPDI timing remain unverified;
do not repeat recovery until the target-side waveform and timing are checked.

## Serial recovery command verification (2026-12-24)

The previously tested Nano image was built with SHA-256
`c956bfa21793c82f21a0f2f66b46ae73562cd40353e77f2ebd1bec06aed7f7eb`,
flashed, and verified by AVRDUDE (19,400 bytes). Multiword serial commands
timed out in the current Android/USB serial path, so use these single-token
aliases instead:

```sh
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@RECOVERY_STATUS'
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@POWER_ON'
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@POWER_OFF'
```

On the verified image, `@RECOVERY_STATUS` returned
`OK D2=1 D3=0 D7=1 HV=0`; `@POWER_ON` returned the exact
`OK POWER ON D7=0 HV=ARMED` handshake; and `@POWER_OFF` returned
`OK POWER OFF D7=1`. These are firmware GPIO/software-state acknowledgements,
not measurements of target VDD or the 12 V UPDI pulse. The checks did not send
an ATtiny device descriptor and did not pulse HV, read its signature, erase,
write fuses, or flash the target. The last bench command left D7 commanded
off and the HV arm cleared.

The earlier Android recovery implementation sent `@POWER_ON` to arm a pulse
that depended on descriptor dispatch. The no-HV diagnostic stalled before
dispatch, so that route did not establish that a pulse occurred. The current
source arms at startup and moves the pulse into descriptor reception, before
UPDI initialization.

## Integrated recovery attempt (2026-12-25)

The versionCode 5 app accepted `OK POWER ON D7=0 HV=ARMED`, then AVRDUDE
failed during initialization with four `timeout/error communicating with
programmer (status -1)` messages. It reported no target signature, erase,
fuse write, or flash write. The post-operation status was
`OK D2=1 D3=0 D7=1 HV=0`, confirming the master was left inactive after the
app reset it. The log does not identify whether the first device descriptor
reached the firmware; because that descriptor triggers the one-shot pulse,
whether a physical HV pulse occurred remains unknown.

A separate `-p m328p` sign-on diagnostic rejected the incompatible target
before sending an ATtiny descriptor. It therefore did not test the 115200
baud transition used by the failed recovery. The experimental recovery CLI
now keeps AVRDUDE at the JTAG2UPDI firmware's 19200 baud default and enables
two verbosity levels to capture the next initialization stage. This is a
diagnostic change, not evidence that the target has been recovered. No further
recovery attempt has been run with the previous Nano image.

The armed recovery and a separate unarmed, no-write probe both timed out while
waiting for the `SET_DEVICE_DESCRIPTOR` response. The no-HV probe had D2, D3,
and D7 inactive. Its AVRDUDE trace confirms that the 299-byte descriptor frame
was sent with the expected length and a valid CRC; earlier short JTAG2 frames
and the later reset response worked. The trace does not show a descriptor
response, and the target signature and all writes remain unverified. The
external-HV firmware leaves UPDI initialization to
`JTAG2::set_device_descriptor()` rather than sending an additional
programming-key/sync sequence, but the descriptor timeout persisted.

The current source adds a no-HV diagnostic which powers the target using
`@POWER_ON_NO_HV`, connects the UPDI data switch using `@UPDI_CONNECT`, sends
only a signature read, captures the firmware's descriptor stage, powers the
target off, and then resets the Nano. It does not arm or request an HV pulse
and performs no writes.
After deploying the matching versionCode 6 app, latest CLI, and Nano image,
run:

```sh
bash "$AF" hv-diagnose --usb-device "$NANO_USB"
```

The logged `HV_DESCRIPTOR_DIAGNOSTIC_STATUS` reports `STEP=1..11`: descriptor
command byte recognized, full body received but CRC rejected, CRC accepted,
valid receive returned after the armed pulse hook, main loop accepted a valid
packet, descriptor dispatch identified, handler entered, external-HV hook
returned, UPDI descriptor initialization returned, and response send completed,
respectively. Stage 11 means a later Nano reset occurred after stage 4 (valid
descriptor received and pulse hook returned) was persisted but before stage 5
(main-loop acceptance) was persisted. A CRC rejection also stores the computed and received CRC bytes in
Nano EEPROM addresses 4 through 7. EEPROM addresses 8 and 9 record the
descriptor command byte at receive and dispatch, respectively. Step 10 confirms
the Nano sent a response on its UART; compare AVRDUDE's trace to establish
whether the host received it. The current Nano image is pinned to SHA-256
`276bdf46159e9151e1bb5d4f088d45a4efac4c6118728d0a10a745dbb59faf72`; it
powers the target and performs a startup HV/UPDI-enable sequence, then arms a
second sequence for the first valid AVRDUDE descriptor. That path power-cycles
target VDD before the pulse and UPDI enable. It retains the no-HV control
commands and descriptor checkpoints. The intermediate
`@HV_RECOVER` serial-command experiment was rejected by the raw command parser;
the app aborted before AVRDUDE, so that attempt did not pulse HV.

### Earlier descriptor-triggered recovery attempt (2026-12-25)

The versionCode 6 app and updated CLI were deployed. The Nano was flashed with
this image and AVRDUDE verified all 19,760 programmed bytes. The integrated
recovery operation skipped bus discovery and any pre-HV signature probe.
AVRDUDE completed JTAG2 sign-on and sent the 298-byte ATtiny descriptor, but
received no descriptor response; its reset then returned
`RSP_NO_TARGET_POWER`. No target signature, erase, fuse write, or flash write
was reported. The app's post-operation status read timed out before it reset
the Nano.

The firmware calls its power-cycle/HV pulse hook after receiving a CRC-valid
descriptor and before UPDI initialization. No oscilloscope capture or
independent target-voltage measurement was made during this attempt, so
electrical delivery of the pulse is unconfirmed. A later EEPROM read showed
stage 11, received command `0x0C`, dispatch command `0xFF`; these values are
inconclusive because diagnostics were not cleared on JTAG2 sign-on and could
be left from an earlier probe. The blocker is the missing descriptor response
after the recovery trigger, not a pre-HV signature check.

### Earlier startup/descriptor-triggered recovery attempt (2026-12-25)

The versionCode 6 app and updated CLI were deployed. The Nano was flashed with
the PCHV-aligned image (`276bdf46159e9151e1bb5d4f088d45a4efac4c6118728d0a10a745dbb59faf72`);
AVRDUDE read back and verified all 19,910 programmed bytes. The integrated
recovery operation skipped bus discovery and any pre-HV signature probe.
AVRDUDE completed JTAG2 sign-on, parsed the ATtiny1614 descriptor, and sent
`SET_DEVICE_DESCRIPTOR`, but received no response. Its reset then returned
`RSP_ILLEGAL_MCU_STATE`, and the app reported AVRDUDE exit status 1. No target
signature, erase, fuse write, or flash write was reported; the requested
`BlinkAllPins` sketch was not programmed.

That image performed pulses at startup and at descriptor dispatch. The log
does not independently establish that the target-side voltage and waveform
were correct, nor that the descriptor handler completed. The next revision
replaced those implicit triggers with a direct pre-AVRDUDE recovery command.

### Explicit pre-AVRDUDE recovery attempt (2026-12-25)

The versionCode 6 app and updated CLI were deployed. The Nano was flashed with
image SHA-256
`13026d5a1a81cc735824063387d92b7bec73c829341e2b3a7001b3660f5a9145`;
AVRDUDE read back and verified all 20,012 programmed bytes. Before starting
AVRDUDE, the app sent `@HV_RECOVER`. The Nano replied
`OK HV RECOVERY PULSE COMPLETE D2=0 D3=0 D7=0`; only after that reply did the
app start JTAG2UPDI. This build waited 49 ms after the 700 us external pulse,
so it did not meet the datasheet's 1–10 us post-pulse timing.

AVRDUDE then failed all ten JTAG2 sign-on attempts with
`programmer is not responding`, before sending an ATtiny descriptor. No target
signature, erase, fuse write, or flash write occurred; `BlinkAllPins` was not
programmed. The app's post-operation status read reported
`D2=1 D3=0 D7=1 HV=0 STEP=0` before it reset the Nano. This is a software GPIO
status, not a measurement of the target. The explicit pulse routine was
invoked, but successful target recovery remains unverified; the current blocker
is loss of JTAG2 sign-on after the pre-AVRDUDE pulse.

### Revised post-pulse timing recovery attempt (2026-12-25)

The firmware was revised to remove the 49 ms post-pulse wait. It now releases
the Nano UPDI output to high impedance, waits 5 us, connects D2, and initiates
the low-going UPDI enable pulse before the key/idle/sync sequence. The Nano
image SHA-256 is
`2069e92ce5d3ddccac791abafb7d24246c0d2001d19801f8c4d00ae79b60727f`;
AVRDUDE read back and verified all 20,004 programmed bytes. This is a software
timing change; neither the post-pulse interval nor the signal at the target was
captured on an oscilloscope.

The integrated BlinkAllPins recovery command received
`OK HV RECOVERY PULSE COMPLETE D2=0 D3=0 D7=0`. AVRDUDE then failed all ten
JTAG2 sign-on attempts with `programmer is not responding`, before sending an
ATtiny descriptor. No signature, erase, fuse write, or flash write occurred;
BlinkAllPins was not programmed. The app's post-operation status read reported
`D2=1 D3=0 D7=1 HV=0 STEP=0` before resetting the Nano. This GPIO status does
not verify pulse voltage or target response.

### Earlier no-HV diagnostic

An earlier probe powered target VDD with D2 still HIGH and therefore did not
test the UPDI link. The `1f7c304e…` image added `@UPDI_CONNECT`; it was flashed
and readback-verified. The updated app logged successful `POWER_ON_NO_HV` and
`UPDI_CONNECT` acknowledgements before the signature-only probe, but AVRDUDE
still timed out at the descriptor. The `90a52fff…` image simplified dispatch and was also flashed/readback-verified.
Its powered, D2-connected, HV-disarmed
signature-only probe again timed out at the descriptor. Live status and
power-off commands timed out while the probe was stuck; the app's Nano reset
restored startup-safe outputs. Post-reset status was D2=1, D3=0, D7=1, HV=0,
STEP=11. The frame-receive checkpoint persisted, but command dispatch did not.
No target signature or writes were observed, and no HV pulse was requested.
During final checks, a status response reported STEP=84 while the EEPROM stage
byte still read 11. An explicit `@POWER_OFF` succeeded; the following status
confirmed D2=1, D3=0, D7=1, HV=0, STEP=0. The STEP mismatch is unresolved.

The handoff wiring uses D2 LOW to connect Nano D6 to target UPDI. Target-power
commands disable signal switches, so `@POWER_ON_NO_HV` alone leaves D2 HIGH and
UPDI disconnected. For a manual no-HV test, issue `@POWER_ON_NO_HV`, then
`@UPDI_CONNECT`, and verify `D2=0 D3=0 D7=0 HV=0` with `@RECOVERY_STATUS`
before probing. `@POWER_OFF` returns the outputs to the safe state. Do not use
`@POWER_ON` for a no-HV test: it arms the one-shot pulse. The app's `hv-diagnose`
command now follows the powered, connected, disarmed sequence and turns target
power off afterward.
No ATtiny writes or
HV pulse were requested; no signature or recovery has been verified.

The Android/Termux build and flash path is:

```sh
REPO=/storage/emulated/0/Download/flasher
AF=/storage/emulated/0/Download/andruino-flash
cp "$REPO/tools/andruino-flash" "$AF"
mkdir -p /storage/emulated/0/Download/andruino/uno
cp -R "$REPO/andruino/uno/uno-jtag2updi-external-hv" \
  /storage/emulated/0/Download/andruino/uno/

bash "$AF" devices
NANO_USB=/dev/bus/usb/001/REPLACE_WITH_CURRENT_NANO_PATH
bash "$AF" flash-sketch --experimental-external-hv --platform nano \
  --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/andruino/uno/uno-jtag2updi-external-hv/jtag2updi.ino
```

The CLI compiles with the Arduino AVR toolchain inside Ubuntu proot, then
flashes via the Android USB service using the Nano old-bootloader profile.
It prints the build SHA-256 and explicitly warns before flashing this
experimental image. Both the builder and the opt-in flash path require the
pinned SHA-256 below; the normal strict-master hash checks remain unchanged,
and generic `flash-platform` cannot bypass either check.

## Parser and D7 verification (2026-12-20)

The host-command parser now splits whitespace-delimited tokens explicitly
instead of relying on `strtok`. The previously tested Nano image, before the
PCHV completion-cycle revision below, was flashed with SHA-256
`536fb06dbc239d6fc80bc62efb49ee3a1138c3ca24d844de9caf770eb144bcda`.
Native Termux serial requests returned:

```text
@POWER OFF -> OK POWER OFF D7=1
@POWER ON  -> OK POWER ON D7=0
@POWER ARM -> OK HV ARMED FOR NEXT DEVICE DESCRIPTOR
```

This verifies command parsing and the active-low D7 output level. It does not
verify voltage at the target. During this parser-only test, the arm was
canceled before any HV pulse or ATtiny operation.
The tested Nano rejected `@HV ARM` with the generic node-command error and
returned an error for `@POWER DISARM`; use `@POWER ARM` to arm and `@POWER ON`
or `@POWER OFF` to cancel an arm. The arm test was canceled with `@POWER ON`,
so no HV pulse or ATtiny operation was run. Target power was left commanded
on.

## ATtiny1614 HV flash attempt (2026-12-20)

The staged `BlinkAllPins` sketch compiled to 963 bytes. It drives PA1-PA7 and
PB0-PB3 together, with 200 ms high and 200 ms low, and excludes PA0/UPDI.
After `@POWER ARM` was acknowledged, both an AVRDUDE signature read and a full
`flash-platform attiny1614` operation failed at `ENTER_PROGMODE` with
`RSP_ILLEGAL_MCU_STATE`. The signature was not read, and AVRDUDE did not reach
its chip erase, fuse-write, or flash-write steps; the sketch was not installed.
The HV activation pulse may have affected UPDI fuse state, which this error
does not report. Do not retry or bypass the error with `-F` until the target
state and the activation sequence have been diagnosed.

## Latest firmware status

The earlier image, SHA-256
`361a826ba08f94bbb8e47b467496c932b7dfbf3fb3f0b67d2118d50913fba8c2`, was
flashed and its `@POWER` commands fell through to the node parser. Its target
attempt reported `RSP_NO_TARGET_POWER` and `RSP_ILLEGAL_MCU_STATE` before any
erase or write.

The previously tested image, SHA-256
`679bb5dec64610d88a5b38d5d4ee93e706ea28ff67df8a1395b05687382ade8a`, was
flashed to the Nano and AVRDUDE verified all 18,290 bytes. The alternate
commands verified D7 logic (`@SWITCH POWER OFF` -> D7=1, `ON` -> D7=0) and
the D2 data switch (`@SWITCH UPDI D2` -> D2=0; `@SWITCH OFF` -> D2=1).
`@SWITCH HV ARM` still timed out. Per the user's request, AVRDUDE was started
immediately after the arm request rather than waiting for target
acknowledgement. AVRDUDE returned `RSP_ILLEGAL_MCU_STATE` twice while entering
program mode and reading the signature; it did not reach chip erase, fuse
writes, or flash writes. Whether the HV pulse occurred is unknown because the
arm response timed out. The final `@SWITCH OFF` succeeded.

## Arm acknowledgment follow-up

Source inspection confirmed explicit acknowledgements in the HV command
handlers. The `SWITCH` handler was changed to avoid disarming before a valid
ARM/DISARM action and then invoking a second GPIO helper. The resulting image,
SHA-256
`e110daae55b9514ffad027845499acdef9f99955a16abacc36b030939203cd6e`, was
flashed and all 18,274 bytes were verified.

After that flash, `@SWITCH HV TEST` returned its expected parser error, but
both `@SWITCH HV ARM` and `@SWITCH HV DISARM` still timed out. `@SWITCH OFF`
continued to respond. `@POWER ARM` fell through to the generic node-command
error. No AVRDUDE operation against the ATtiny or device descriptor was sent
during these checks, so no HV pulse or target write was initiated. The final
`@SWITCH OFF` requested the inactive switch state. The arm-acknowledgement
failure remains unresolved; do not proceed to a target signature or flash
attempt until it is fixed.

The service's `BUS_PREP` timeout is expected in this wiring: Nano D5 is the
separate control-bus line and is not connected for this direct UPDI setup. The
CLI correctly fell back to the D6-to-target UPDI path. The unresolved failure
is target UPDI communication, not the unused D5 bus.

The user reports observing the D3 pulse with an oscilloscope at the target
UPDI node. No numerical amplitude/duration or capture is recorded here, so
the waveform has not been independently verified.

## Firmware control signals

The recovery profile assumes an ATmega328P Nano/Uno and uses three logic
outputs:

| Nano pin | MCU pin | Function | Off level | Active level |
|---|---|---|---|---|
| D2 | PD2 | Connect Nano D6 to target UPDI | High | Low |
| D3 | PD3 | Enable the external 12 V UPDI branch | Low | High |
| D7 | PD7 | Target VDD back-to-back PMOS switch | High | Low |

These polarities reflect the user's wiring description. The code initializes
all three outputs to their inactive levels; hardware biasing must also keep
them inactive while the Nano is in reset. D7 is reserved for target power and
is not available as a generic UPDI switch. The manual `SWITCH HV` diagnostic
command remains locked.

Nano D6 is the UPDI data output; D2 switches it to the target. D3 controls
the separate external 12 V branch, and D7 switches target VDD. D5 is the
control-bus line for node communication and is unused in the current direct
target setup.

The firmware assumes D3 controls a properly rated external 12 V switch; a Nano
GPIO must not directly drive a PMOS high-side gate referenced to 12 V. It also
assumes the D2 and D3 paths each have their reported 10 kOhm series resistance
to the shared UPDI node, with common ground. The user reports observing a D3
pulse on the oscilloscope at target UPDI; its numerical amplitude and duration
are not recorded here, and the capture has not been independently reviewed.

The current image keeps HV inactive at startup. Android sends `@HV_ARM` before
AVRDUDE; this only arms the one-shot. AVRDUDE performs its normal JTAG2 sign-on
first. When the ATtiny1614 descriptor arrives, the Nano power-cycles target VDD,
waits 65 ms for POR/start-up, applies the 700 us external-HV pulse, waits 5 us
after HV release, and performs the UPDI-enable handshake. The existing
JTAG2UPDI descriptor handler then immediately performs its standard double
BREAK and target initialization. The older `@HV_RECOVER` pre-sign-on command
is rejected so the pulse cannot be run in the wrong place. `@POWER_OFF` remains
available when the raw serial command path responds.
Manual switching to ordinary UPDI has not been validated on the current serial
command path; do not use the historical multiword `@SWITCH` examples below as
live instructions. The Android service resets the Nano after AVRDUDE, returning
outputs to their startup-off state.

The no-HV descriptor diagnostic is optional and is not a prerequisite for
recovery: a target whose UPDI is disabled cannot be expected to answer a
pre-recovery signature read. The integrated recovery path arms at 19200 baud,
then launches AVRDUDE without a pre-HV signature read. The pulse occurs during
descriptor dispatch, after sign-on and immediately before normal JTAG2UPDI
target initialization.

```sh
bash "$AF" flash-sketch --experimental-hv-recovery --yes --platform attiny1614 \
  --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/andruino/attiny1614/BlinkAllPins
```

This single operation arms the Nano, receives AVRDUDE's target descriptor,
performs the PCHV sequence and UPDI-enable handshake, then continues through
the standard JTAG2UPDI descriptor BREAK, signature, chip erase/fuse setup, and
flash write/verify. It avoids a pre-HV signature probe. The optional
`signature --experimental-hv-recovery` command also spends one pulse and is not
a voltage/timing measurement. The descriptor-triggered sequence powers VDD off
for 115 ms, turns it on and waits 65 ms, pulses D3 for 700 us, releases the UPDI
line for 5 us, connects D2, drives the UPDI-enable low pulse, and performs the
key/idle/SYNC steps. `JTAG2::set_device_descriptor()` then sends the normal
double BREAK and initializes UPDI. At `GO`, firmware turns off HV and isolates
D6 while leaving target VDD on. At `SIGN_OFF`, it power-cycles VDD once more
to apply fuse changes. After AVRDUDE exits, Android resets the Nano, returning
outputs to startup-off state and potentially leaving the target unpowered.

The versionCode 4 recovery handshake used `@RECOVERY ARM`, but the live Nano
returned `ERR NODE USES 1 THROUGH 7 CMD=RECOVERY ARG=ARM` despite a matching
flash readback. `@POWER ARM` produced the analogous parser error and
`@SWITCH HV ARM` timed out. The former versionCode 5 path sent `@POWER_ON` and
required a distinct `HV=ARMED` acknowledgement.

The 2026-12-24 signature request ran with the installed Android app at
versionCode 1, which ignored the recovery flag; it performed a normal
signature read and returned `RSP_NO_TARGET_POWER`. No HV pulse or flash write
was performed by that request.

Earlier tests used versionCode 5 and 6 APKs. USB paths are ephemeral; query
`andruino-flash devices` after reconnecting the Nano. Deploy the updated app,
CLI, and matching Nano image before recovery.

## Recovery arm and current test status

The former recovery arm used `@POWER_ON`; its acknowledgement did not itself
pulse HV. The pre-sign-on `@HV_RECOVER` operation is now rejected. VersionCode
7 arms with `@HV_ARM`, and only the JTAG2 descriptor handler may consume that
arm and trigger the pulse. `@POWER_OFF` remains available to disarm and turn
target power off when the raw serial path responds.

The versionCode 4 Nano image was flashed and independently rebuilt with the
same SHA-256, `738c981078ece638037e982f693cf79d07ec3fe286d5a654669ae7904f264adc`;
all 18,476 programmed bytes in the saved readback match. Nevertheless,
`@RECOVERY ARM`, `@RECOVERY DISARM`, and `@POWER ARM` produced the generic
node-parser error, while `@SWITCH HV ARM` timed out. `@SWITCH POWER OFF`
returned `OK POWER OFF D7=1`. OFF was issued after each diagnostic, leaving
target power commanded off. Those earlier parser tests did not send a target
descriptor or trigger an HV sequence.

The user's oscilloscope observation at target UPDI is noted above, but its
amplitude and target-side timing remain unverified. The pre-sign-on pulse
experiment failed at AVRDUDE sign-on. The corrected descriptor-triggered
workflow has not yet been run on hardware; no target signature, fuse recovery,
or flash verification has been recorded.

This lifecycle follows [dlloydev's PCHV command ordering](https://github.com/Dlloydev/jtag2updi/blob/master/jtag2updi.cpp)
and [Nano HV-UPDI documentation](https://github.com/Dlloydev/jtag2updi/wiki/Arduino-Nano-HV-UPDI-Programmer),
adapted to the external D3 pulse and active-low D2/D7 switches; it does not
copy the charge-pump implementation. The pulse and switch circuit remain experimental.
The user reports observing the D3 pulse with an oscilloscope at the target
UPDI node, but no numerical waveform data or capture is recorded here; UPDI
timing through the reported 10 kOhm series resistor remains unverified. The
current image arms a one-shot before AVRDUDE and performs one
power-cycle/pulse/UPDI-enable sequence at descriptor dispatch, immediately
before the normal JTAG2UPDI BREAK.

The pins and polarities are compile-time settings in `sys.h`. The custom firmware `main()`
bypasses Arduino core initialization, so `ControlBus::init()` explicitly
enables the ADC before using `analogRead()`. The current image is the
descriptor-triggered recovery build described above. The electrical circuit, target
voltage, and pulse waveform remain independently unverified.
The user reports the 12 V source must remain energized and confirmed the D3
switch holds its target-side output off during Nano reset. Do not start target
recovery with a different wiring configuration; the attempted operation used
the reported D2/D3/D7 polarity and the user's reported oscilloscope-tested
setup.

## Nano switch/sense bench checkpoint (2026-12-19)

Later readings and user workflow preferences are recorded in
[`NANO_SWITCH_BENCH_HANDOFF.md`](./NANO_SWITCH_BENCH_HANDOFF.md). The wiring
description below is historical; the user later changed the 1 kOhm wiring, so
do not assume it still describes the breadboard.

The serial `@SET` results below came from the separate `NanoPinLoopback`
sketch, not the experimental external-HV firmware. `@SET` drives the Nano pin
to the requested raw logic level and reports the ADC inputs; it does not enable
a 12 V UPDI path. The target UPDI was kept separate. These are historical
bench readings from the modified divider setup, not an instruction to connect
12 V while running the bare GPIO loopback procedure in the sketch README.

```sh
bash "$AF" serial --baud 19200 '@SET D2 0'
bash "$AF" serial --baud 19200 '@SET D2 1'
bash "$AF" serial --baud 19200 '@SET D3 0'
bash "$AF" serial --baud 19200 '@SET D3 1'
```

The reported D2/A2 readings were 4.985 V with D2 LOW and approximately 0 V
with D2 HIGH, confirming the tested 5 V path is active-low. The reported D3/A3
readings were 3.920 V with D3 LOW and 0.078 V with D3 HIGH. The D3 hardware at
this checkpoint is a 2N7000 shunt across the divider's 1 kOhm lower resistor,
not a series 12 V switch:

```text
+12 V --- 2.2 kOhm ---+--- A3
                      +--- 2N7000 drain
                      +--- 1 kOhm --- GND
                           2N7000 source --- GND
D3 ----------------------- 2N7000 gate
Nano GND ----------------- 12 V supply GND
```

With D3 LOW, the 2N7000 is off and the divider gives about 3.75 V at nominal
12 V. With D3 HIGH, it turns on and shunts the 1 kOhm resistor, pulling A3
near ground. The measured 3.920 V would correspond to about 12.5 V at the
divider input if the resistor values are exact. These are reported bench
readings, not independent measurements; the firmware estimates millivolts
using nominal 5000 mV AVcc.

The 1 kOhm lower resistor is essential: removing it can let A3 rise toward
12 V when the 2N7000 is off, which can damage the Nano. Confirm the maximum
supply voltage, resistor values, common ground, transistor pinout, reset-state
gate bias, and that A3 remains below Nano VCC under all conditions. This
divider/shunt only changes the sensed node; it does not switch 12 V to UPDI.
Keep A3 and the 12 V circuit disconnected from D6/PA0. The experimental
firmware's `SWITCH HV` command remains locked.
