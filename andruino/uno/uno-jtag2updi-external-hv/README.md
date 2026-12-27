# Experimental external-HV UPDI firmware

This isolated ATmega328P variant is based on the strict-source control-bus
master and adds compile-time external-HV/data/VDD switch controls for the
user-reported Nano D2/D3/D7 wiring. It is not the verified strict master and
must not replace its archived image.

## Dlloydev-timing experiment

The optional `--dlloydev-timing` builder flag selects an unverified timing
variant for the existing external-switch circuit. Following the ordering in
[Dlloydev's Nano source](https://github.com/Dlloydev/jtag2updi/tree/5fa804a90ce5553735ee8819a8e704a61029aa41),
it commands target power on, waits 1 ms, pulses D3 for 700 us and waits 49 ms
after switching HV off before connecting D2 and starting the existing
UPDI-enable sequence. D6 is high impedance and D2 is disconnected during
the pulse and waiting period. The 115 ms power-off interval and final
power cycle are unchanged. GPIO timing does not measure target VDD or UPDI,
and Dlloydev's original charge pump is not the external D3 switch.

## Target-power-on variant

The `--power-on-115k` builder option selects the direct-recovery variant with
target power commanded on by default. It leaves power on after ordinary
recovery; an HV activation still cycles target power, and a fuse or lock
write schedules a cycle on sign-off. Explicit power-off remains available.
Target firmware can start running as soon as the Nano starts this variant.
The reported D7 pull-up turns power off during Nano reset, so uninterrupted
power through a Nano reset cannot be guaranteed in software. The Android app
currently resets the Nano after AVRDUDE.

The SHA-256 is
`56566262faac2bd25c2c6863faa6577ff46b97af6219b1e96dae2ccddf95216e`;
the workspace CLI selects it with
`--experimental-external-hv-power-on-115k`. It was installed and D7 was
reported LOW with HV off; voltage was not measured. Signature reads failed,
so the ATtiny blink sketch has not been flashed. See the
[test record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#target-power-on-by-default-2026-12-26).

The separately gated `--power-on-57600` build retains that power policy but
uses 57600 baud for the Nano-to-target UPDI link. Its SHA-256 is
`3db93d2593388f8f436f528b86bd2021122eaa01081a17040c6b87cc79412702`;
the workspace CLI selects it with
`--experimental-external-hv-power-on-57600`. It was installed and verified,
but an HV-assisted signature probe failed both before and after a direct erase
attempt; erase remains unconfirmed and no target fuse or application-flash
write was attempted. See the
[test record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#slower-target-link-recovery-attempt-2026-12-26).

The separately gated `--sense-a7` diagnostic adds `@A7_READ` and the active
`@A7_HV_PULSE` command; the workspace CLI build option is
`--experimental-external-hv-sense-a7`. The latter power-cycles the target and
samples one commanded 200 us HV pulse, without sending UPDI keys or target
writes. Its pinned image SHA-256 is
`913a5565c888441aecaf5dd7d9adad3547feb79a75413132ea480caf4d27d915`.
Interpret A7 codes only with the connected divider and ADC reference in mind;
single samples do not establish pulse shape or target power. See the
[A7 test record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#a7-updi-feedback-2026-12-26).

The separately gated `--sense-a7-release` build adds an early post-HV-release
ADC sample to `@A7_HV_PULSE` while keeping the UPDI data path isolated. The
workspace CLI option is `--experimental-external-hv-sense-a7-release`;
its pinned SHA-256 is
`f118dca03c66468f46eb13a8dd17a34c223e1a3cde4e58b20a039285f0fa4e5f`.
Its sample timing is approximate and does not establish the voltage at the
normal recovery path's D2-connect instant. See the
[diagnostic results](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#a7-data-path-and-hv-release-diagnosis-2026-12-27).

The separately gated `--sense-a6` build additionally supports `@A6_READ`
and reports the raw ADC code. Its workspace CLI option is
`--experimental-external-hv-sense-a6`; its pinned SHA-256 is
`1c7d29e453b5e1c1385e2dc839c7a6caf5c5bf8891c006d53fa9a4374286c964`.
Interpret the code using the actual A6 wiring and ADC reference. This image
retains the destructive erase commands and the original A7-release recovery
timing, not the separate datasheet-inspired trigger timing. See the
[replacement target record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#replacement-attiny-and-a6-supply-feedback-2026-12-27).

The separately gated `--sense-bandgap` build adds `@A6_VREF`, `@A7_VREF`,
and `@A7_HV_VREF`; the workspace CLI option is
`--experimental-external-hv-sense-bandgap`. Its SHA-256 is
`308fbd0e09c696cfbcc02caf97648ae6d11defa62e45b1bb46f23efadde67e53`.
The commands report raw bandgap ADC codes. AVCC estimates use a nominal
1.1 V bandgap, not a calibrated measurement; HV reference sampling occurs
after the pulse. See the [voltage estimator notes](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#configurable-adc-voltage-estimates).

The separately gated `--sense-bandgap-d2-high` build changes the D2 data
switch to active-high and identifies this polarity to the live estimator.
Its workspace CLI option is `--experimental-external-hv-sense-bandgap-d2-high`;
its SHA-256 is
`89447f72379024304077654ced88529e8eadd906b526c1f2ac1e4b1a661a5af6`.
It is not hardware verified. Check reset/bootloader switch states, HV peak,
and A7 input protection before upload or use; see the voltage estimator
notes. The older `--sense-bandgap` image has the opposite D2 polarity.

## Datasheet-inspired trigger variants

The separately gated `--timing-225k` and `--timing-57600` builds use the
power-on-default and A7-release diagnostics but remove the driven-high delay
before the UPDI low trigger. Their workspace CLI options are
`--experimental-external-hv-timing-225k` and
`--experimental-external-hv-timing-57600`; their pinned SHA-256 values are
`4b28f4a846d784c83759fa05a0aab8ccddbb098d597c4dcc8ee368786831bfa9` and
`e6497d282fe880b18da0cb665b17e2a99c4b0385888c25f86d3994a8d724c363`.
Both failed to obtain a target signature. The target-side timing and HV
isolation remain unverified; see the
[test record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#datasheet-inspired-trigger-retry-2026-12-27)
before further operation. These images retain destructive erase commands.

## Experimental chip-erase variant

The separately gated `--chip-erase` builder option uses the Dlloydev timing
above and adds the destructive `@HV_ERASE_CONFIRM` serial command. It sends
the chip-erase key before any signature read, checks key status, requests
reset, and checks system status. It does not write application flash or
fuses. A success response indicates only that the expected status was
observed; read the signature and verify flash before asserting erase success.
Any error after sending the keys leaves the erase outcome unknown.

The pinned image SHA-256 is
`276ebc8d946a07130bfb47e4fa65f917755d3819a95acad7ea5b2eed17360355`.
The workspace CLI selects it explicitly with
`--experimental-external-hv-chip-erase`; existing images and options are
unchanged. The installed Termux CLI is not updated automatically. This
variant is experimental and can erase target firmware and possibly EEPROM.

The first live attempt returned `ERR ERASE KEY NOT ACCEPTED; OUTCOME UNKNOWN`.
The low-level receiver does not validate parity or framing, so this response
does not establish that the status byte came from the target. No fuse or
target firmware write was attempted. See the
[live-test record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#direct-hv-chip-erase-attempt-2026-12-26)
before any further attempt.

Two later variants selected by `--force-chip-erase` and
`--force-chip-erase-115k` issue reset without requiring key-status feedback.
Both use a 2 ms power-on delay, 200 us commanded pulse, and 10 us post-pulse
delay; the second uses 115200 UPDI baud. The workspace CLI selects them with
`--experimental-external-hv-force-erase` and
`--experimental-external-hv-force-erase-115k` respectively. The 115200-baud
attempt reported an acknowledgement, but its following signature was wrong.
Neither erase nor normal flashability was verified; see the
[direct-reset test record](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md#direct-erase-and-reset-without-key-status-prerequisite-2026-12-26).
The destructive raw command is `@HV_FORCE_ERASE_CONFIRM`; it has no additional
confirmation prompt. Do not repeat it solely on the basis of an unknown
outcome.

For a separately authorized attempt using the workspace CLI:

```sh
bash /storage/emulated/0/Download/flasher/tools/andruino-flash flash-sketch \
  --experimental-external-hv-chip-erase --platform nano --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/flasher/andruino/uno/uno-jtag2updi-external-hv/jtag2updi.ino
bash /storage/emulated/0/Download/flasher/tools/andruino-flash serial \
  --usb-device "$NANO_USB" --baud 19200 '@HV_ERASE_CONFIRM'
```

The second command attempts destructive erase immediately; there is no
additional prompt. Do not retry merely because the outcome is unknown.

## Building the Dlloydev-timing variant

To build without operating hardware, from the repository root:

```sh
bash andruino/uno/uno-jtag2updi-external-hv/build-external-hv-master.sh \
  andruino/uno/uno-jtag2updi-external-hv /path/to/new-output.hex \
  --dlloydev-timing
```

The expected SHA-256 is
`0eb791dbc75dca7583f8e32b4f8657a73c712318f328a953cc0500556db876c1`.
The default two-argument builder still produces the older pinned image. The
workspace CLI selects the new image separately with
`--experimental-external-hv-dlloydev`, and checks its own pinned hash. The
installed Termux CLI is not automatically updated by changing the workspace
copy. Actual target power, HV amplitude/duration, release and UPDI waveforms
remain unverified; a multimeter cannot establish the microsecond pulse duration.

One user-authorized live signature test failed with
`RSP_ILLEGAL_MCU_STATE` before a signature was read. The new image is not
validated for target programming. See
[`docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md`](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md)
for the test and remaining limitations.

For an explicitly authorized Nano installation, the workspace CLI can select
this variant without changing the existing default:

```sh
bash /storage/emulated/0/Download/flasher/tools/andruino-flash flash-sketch \
  --experimental-external-hv-dlloydev --platform nano --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/flasher/andruino/uno/uno-jtag2updi-external-hv/jtag2updi.ino
```

On Android, invoke it through the Termux CLI's explicit experimental path:

```sh
andruino-flash flash-sketch --experimental-external-hv --platform nano \
  --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/andruino/uno/uno-jtag2updi-external-hv/jtag2updi.ino
```

The CLI compiles in the Ubuntu proot and flashes through the Android USB
service. The control outputs and activation sequence are documented in
[`docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md`](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md).
The rebuilt source image SHA-256 is
`206fcc81f6f27e5b336c06c707729a4cb231c079f1265ab34dd40861d58a9e1c`, pinned
in the builder and CLI. HV remains inactive until manually enabled or
the armed descriptor sequence runs. AVRDUDE performs its ordinary JTAG2 sign-on;
when its ATtiny1614 descriptor arrives, the Nano power-cycles target VDD,
waits 65 ms for POR/start-up, applies the 700 us external-HV pulse, observes the
5 us post-pulse high-impedance interval, and runs the UPDI-enable key/idle/sync
sequence. The existing JTAG2UPDI descriptor handler then performs its standard
double-BREAK and target initialization. This ordering keeps the enable/BREAK
sequence adjacent and avoids spending the UPDI start-up window during AVRDUDE
sign-on. No pre-recovery signature probe is made.

The serial arm acknowledgement confirms only that the Nano armed the one-shot
sequence. It does not verify target voltage or waveform timing. The 2026-12-26
integrated attempt reached the descriptor response but failed with
`RSP_ILLEGAL_MCU_STATE` before target signature or flash. Do not treat this
experimental recovery workflow as verified.

For disconnected-breadboard switch tests, the serial commands `@D2_ON`,
`@D2_OFF`, `@D3_ON`, `@D3_OFF`, `@D7_ON`, and `@D7_OFF` control the switches
independently. Each cancels a pending HV recovery arm. D2 and D7 are active
low; D3 is active high. `@D3_ON` remains on until turned off, the Nano resets,
or another command disables HV; use it only with the target disconnected, and
turn it off before reconnecting anything. The reported GPIO level is not a
measurement of the switch output.

For UPDI node voltage measurements with the ATtiny removed, `@UPDI_TEST_IDLE`
drives D6 high through D2, `@UPDI_TEST_LOW` drives D6 low through D2, and
`@UPDI_TEST_HV` isolates D2 and D6 before enabling D3. `@UPDI_TEST_OFF`
disconnects both switches and makes D6 high impedance. These commands do not
change D7 and cancel a pending recovery arm. Each state persists until another
command or reset; in particular, HV is not automatically pulsed off. They
simulate voltage levels only, not the recovery sequence or its timing.

```sh
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@RECOVERY_STATUS'
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@POWER_ON_NO_HV'
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@UPDI_CONNECT'
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@POWER_ON'
bash "$AF" serial --usb-device "$NANO_USB" --baud 19200 '@POWER_OFF'
```

The previous live Nano returned `OK D2=1 D3=0 D7=1 HV=0` for status,
`OK POWER ON D7=0 HV=ARMED` for power-on/arm, and
`OK POWER OFF D7=1` for power-off. These are GPIO/software acknowledgements,
not voltage measurements. `@POWER_ON_NO_HV` returns
`OK POWER ON D7=0 HV=DISARMED`; it provides target power for non-destructive
UPDI diagnostics without arming the pulse. The handoff wiring requires D2 LOW
to connect Nano D6 to target UPDI; `@UPDI_CONNECT` performs that connection
without arming HV. `@POWER_OFF` disarms HV and turns target power off. See the
experimental procedure for the still-unverified breadboard voltage/pulse checks.

The no-HV `hv-diagnose` remains optional. A bricked target's pre-recovery
signature response is not a prerequisite.

For direct ATtiny1614 recovery, `andruino-flash` has an explicit
`--experimental-hv-recovery` mode. Android sends `@HV_ARM` at 19200 baud, then
starts AVRDUDE. The Nano waits for AVRDUDE's JTAG2 sign-on and ATtiny1614 device
descriptor before power-cycling target VDD, applying the HV/UPDI-enable
sequence, and continuing with the ordinary descriptor BREAK and initialization.
No pre-recovery signature probe is required. `@POWER_OFF` remains available
when the raw serial path responds.

Use one integrated
`flash-sketch --experimental-hv-recovery --yes` operation. It arms the
one-shot, lets AVRDUDE complete sign-on, then runs the recovery sequence
immediately before JTAG2UPDI target initialization, chip erase/fuse changes,
and sketch write/verify. Do not run a separate signature probe first. This
procedure remains experimental; the arm reply does not prove pulse voltage,
width, or electrical delivery at the target.

VersionCode 8 is required by the updated CLI. The new Nano image hash is pinned
in `build-external-hv-master.sh` and the CLI. VersionCode 4 firmware's `@RECOVERY ARM`,
`@RECOVERY DISARM`, and `@POWER ARM` requests returned the generic node-parser
error; `@SWITCH HV ARM` timed out. The former versionCode 5 path sent the
single-token `@POWER_ON` command and required the explicit `HV=ARMED`
acknowledgement. Deploy the updated app and Nano image before recovery.

The descriptor-triggered PCHV operation power-cycles target VDD for 115 ms,
waits 65 ms after power-on, pulses D3 for 700 us, observes a 5 us post-HV
high-impedance interval, connects D2, and performs the UPDI-enable key/idle/SYNC
sequence. The normal JTAG2UPDI descriptor handler then sends its double BREAK
and continues target initialization. On `SIGN_OFF`, it
isolates the signal paths and power-cycles VDD once more to apply fuse changes,
following [dlloydev's PCHV ordering](https://github.com/Dlloydev/jtag2updi/blob/master/jtag2updi.cpp).
The user reports observing the D3 pulse at target UPDI; numerical waveform
data and UPDI timing through the 10 kOhm series resistor remain unverified.
