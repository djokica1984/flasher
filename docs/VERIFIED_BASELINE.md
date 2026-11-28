# Verified build and hardware baseline

Last recorded: 2026-11-28. This is the reproducibility record for the
Uno/Nano ATtiny1614 system. It records the seven-node Nano USB-C test using an
Uno running ArduinoISP, as well as earlier Uno/Nano and single-node tests. It
also distinguishes the exact-image Nano test from the failed Nano-profile
rebuild; those are different firmware images.

## Canonical sources

- The archived known-good master is the strict-source image below. Its exact
  source snapshot is
  [`releases/uno-jtag2updi/strict-source/`](../releases/uno-jtag2updi/strict-source/).
  Do not use `flash-sketch` on `andruino/uno/jtag2updi/jtag2updi.ino` as a
  substitute.
- The Uno package
  [`andruino/uno/uno-jtag2updi-strict/`](../andruino/uno/uno-jtag2updi-strict/)
  has a task-specific, experimental `MOVE` forwarding extension and a 128-byte
  bus-response buffer and accurate discovered-node reporting for the
  single-node L298N test. The larger buffer is required for the detailed
  `STATUS` reply once encoder counts reach four digits. Its builder checks
  SHA-256
  `da81995aad8792513af0e7d5a3aa28956d7c2c1abb465b91e2f9521ce31f96cd`; this
  variant is not the archived known-good master or the Nano image.
  For a direct serial-bootloader upload, Nano uses
  `arduino:avr:nano:cpu=atmega328old` (old bootloader, 57,600 baud). It can
  also be programmed through ArduinoISP over SPI, as in the 2026-11-28 test.
  Do not treat `andruino/nano/jtag2updi/` as a Nano source of truth.
- The source-built image that passed the latest Nano test was 15,216 bytes and
  had SHA-256
  `19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`.
  The checked-in `releases/uno-jtag2updi/uno-jtag2updi-strict.hex` has the
  same hash and serves as a reference; from-source flashing uses the newly
  generated build output, not that checked-in HEX. "Strict" is only its
  filename, not a firmware version.
- The communication bus is half-duplex on the same master D5 line for either
  board. In the 2026-11-28 test, the Nano's D5 communication and D6 UPDI
  connections were restored before discovery; all seven nodes were then
  programmed sequentially through the selected UPDI route. This does not mean
  that all seven UPDI targets were programmed simultaneously.
- The address-specific node sketches are
  `andruino/attiny1614/BlinkNode1/BlinkNode1.ino` through `BlinkNode7`. Each
  uses the shared `AndruinoBusNode` library and its corresponding node address.
- Android USB permissions belong to the attached USB device/connection and
  may need approval again after reconnecting. USB device paths are ephemeral;
  rediscover them with `andruino-flash devices`.

### Recovered strict-image source

The complete source snapshot that reproduces the archived strict master HEX is
saved at
[`releases/uno-jtag2updi/strict-source/`](../releases/uno-jtag2updi/strict-source/)
and copied into board-specific packages at
[`andruino/uno/uno-jtag2updi-strict/`](../andruino/uno/uno-jtag2updi-strict/)
and [`andruino/nano/nano-jtag2updi-strict/`](../andruino/nano/nano-jtag2updi-strict/).
The archived snapshot—not the ordinary Arduino CLI build—reproduces the
known-good master image. Rebuilding this snapshot with
[`tools/build-uno-firmware.ps1`](../tools/build-uno-firmware.ps1), Arduino AVR
Boards core `1.8.8`, and AVR-GCC
`7.3.0-atmel3.6.1-arduino7` produced SHA-256
`19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`, exactly
matching the archived strict HEX. The custom PowerShell build is significant:
Arduino CLI builds of this source with the Termux toolchain did not reproduce
the image. The Uno package has since diverged in its control-bus command parser
to support bounded `MOVE FORWARD|REVERSE 1..512` forwarding, size the response
buffer for the detailed L298N `STATUS` reply, and report only discovered nodes;
its custom builder pins the resulting task-specific hash listed above.

The phone copy at
`/storage/emulated/0/Download/strict-source-recovery/git-7f03242/jtag2updi`
was recovered and compared against the repository snapshot: all 25 source
files match byte-for-byte. The phone directory also contains a separately
generated `jtag2updi.ino.hex`; that file is not the verified strict image and
was not used. Rebuilding the repository source set with the custom builder
again produced the expected strict-image SHA-256 above. The default source for
[`tools/build-uno-firmware.ps1`](../tools/build-uno-firmware.ps1) now points to
the UNO strict package so a default build cannot accidentally select the
newer non-strict `andruino/uno/jtag2updi` tree.

## HEX provenance audit

The repository tracks three HEX files, all for the master MCU; it does not
track prebuilt ATtiny1614 node HEX files. The node HEX is generated from the
tracked sketch when `andruino-flash` builds or flashes it.

| HEX | Source and reproducible build | Result |
|---|---|---|
| [`uno-jtag2updi-strict.hex`](../releases/uno-jtag2updi/uno-jtag2updi-strict.hex) | Exact snapshot in [`strict-source/`](../releases/uno-jtag2updi/strict-source/), built with [`build-uno-firmware.ps1`](../tools/build-uno-firmware.ps1) and the explicit `-SourceDirectory ".\releases\uno-jtag2updi\strict-source"` argument. | SHA-256 `19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`; byte-for-byte reproduced and passed the documented Uno/Nano tests. |
| [`jtag2updi-fixed.hex`](../releases/uno-jtag2updi/jtag2updi-fixed.hex) | [`andruino/uno/jtag2updi/`](../andruino/uno/jtag2updi/) including its `.ino`, `.cpp`, and `.h` files; use `build-uno-firmware.ps1` with `-SourceDirectory ".\andruino\uno\jtag2updi"`. | SHA-256 `19cc9817511668e7c8f416b3a98e9ec57fa4bbf329e0ced53af1ce86972f2e01`; independently rebuilt to an exact match during this audit. It is not a hardware-verified image and is not the image used by the current L298N test. |
| [`jtag2updi-nano-old-bootloader.hex`](../releases/nano-jtag2updi/jtag2updi-nano-old-bootloader.hex) | The same [`andruino/uno/jtag2updi/`](../andruino/uno/jtag2updi/) source, compiled in Termux/Ubuntu with `arduino-cli compile --fqbn arduino:avr:nano:cpu=atmega328old`. Its 24 Arduino source files on the phone matched the tracked package. The corresponding source build is intentionally blocked by the `andruino-flash` Nano safeguard; compile directly with Arduino CLI for reproduction, but do not flash this failed comparison image. | SHA-256 `8cd615fdae4d2e67c2ce5bc51669fda72df3b801a759ead9262d0223ba23b940`; this audit reproduced the exact hash. AVRDUDE read-back succeeded, but bus discovery failed. |

To reproduce the Nano-profile comparison HEX without flashing it, run in
Termux:

```sh
OUT="$HOME/nano-jtag2updi-build"
mkdir -p "$OUT"
proot-distro login ubuntu -- arduino-cli compile \
  --fqbn arduino:avr:nano:cpu=atmega328old \
  --output-dir "$OUT" \
  /storage/emulated/0/Download/andruino/uno/jtag2updi
sha256sum "$OUT/jtag2updi.ino.hex"
```

The expected hash is the Nano artifact listed above. This intentionally uses
the old-bootloader profile and does not make the failed image suitable for
use.

The L298N test's operational master is a separate, generated image—not one of
the tracked release HEX files. Build it from
[`andruino/uno/uno-jtag2updi-strict/`](../andruino/uno/uno-jtag2updi-strict/)
with `build-strict-master.sh`; the expected SHA-256 is
`da81995aad8792513af0e7d5a3aa28956d7c2c1abb465b91e2f9521ce31f96cd`.

For the ATtiny1614 nodes, `BlinkNode1` through `BlinkNode7` have checked-in
sketches and use the checked-in
[`AndruinoBusNode` library](../andruino/attiny1614/libraries/AndruinoBusNode/).
The L298N Node 1 sketch is
[`L298NNode1.ino`](../andruino/attiny1614/L298NNode1/L298NNode1.ino); it is
self-contained apart from the Arduino/megaTinyCore libraries. The Termux copy
of this sketch and the tracked library source were hash-verified. Rebuilding
with the documented `megaTinyCore` 2.6.11 configuration produced 8,147 bytes
and HEX SHA-256
`146bf6e4ad7494a80515eae4d106d19df76e271e5943eba5be020f3fc07fd987`.
This node HEX is a build product, not a committed artifact; use the source
sketch and `andruino-flash` to regenerate it without flashing:

```sh
ROOT=/storage/emulated/0/Download/andruino
andruino-flash build --platform attiny1614 \
  "$ROOT/attiny1614/L298NNode1/L298NNode1.ino"
sha256sum "$ROOT/attiny1614/L298NNode1/L298NNode1.ino.hex"
```

### Current source fingerprints

SHA-256 values for the current checked-out source files:

These hashes describe the current working source tree, which has changes made
after the recovered strict-image snapshot. Use the saved snapshot above to
reproduce the strict HEX.

| File | SHA-256 |
|---|---|
| `andruino/uno/jtag2updi/jtag2updi.ino` | `01ba4719c80b6fe911b091a7c05124b64eeece964e09c058ef8f9805daca546b` |
| `andruino/uno/jtag2updi/control_bus.cpp` | `0bb28911e175f3cab5ea1620d3b81cd1f54ef6ed492d49d23814c2e323e2ec04` |
| `andruino/uno/jtag2updi/JTAG2.cpp` | `dd5cd55a849ad4566c2b1045fcb756b87a97c143f8eb99cf712d32b4c1147cc1` |
| `andruino/attiny1614/libraries/AndruinoBusNode/src/attiny_bus_node.h` | `9343dd4caa87ca6de54ee2a098f430a0194b97f7e1cfe5e2ae97179d003fb8b9` |
| `app/src/main/java/com/example/andruinoflash/FlashService.kt` | `6ad90c204c9728c07c73bdcd4ad376aa43f3c808503fc75fcab6c7ca828feb7a` |

### Address-specific node sketch fingerprints

| Sketch | SHA-256 |
|---|---|
| `BlinkNode1.ino` | `16c2b6d36c3a208915cf02eb2bec4b7e049798cb3900bad4c22bc5986b15252e` |
| `BlinkNode2.ino` | `272fb1cbc1d59b2ba5f966bd901e1c6f54705a9966c8a7fbd874f1f6f60ec928` |
| `BlinkNode3.ino` | `a6ba222f9aa89c181af64412ba983014217269a0378c880ad4f6f2827b3f0be5` |
| `BlinkNode4.ino` | `2bfe73933a3c8744f5d8bfc32c23b3e499117cb12feaf9da5252341fd6c8a79a` |
| `BlinkNode5.ino` | `6f438d1a245a5d514e63d8ab70ab6fcad57296e1c7511431d5220a7bab4754bb` |
| `BlinkNode6.ino` | `9f1ebca8afa089240c3592f8b641435131adf998080f792e79914a9b0140bb7f` |
| `BlinkNode7.ino` | `a2d701fdabf8710a7e0ef15e0fb59e941ad9c1a8e8a9b39138de97b076dd1dcd` |

## Tested toolchain and app

| Component | Tested version/configuration |
|---|---|
| Phone | Samsung SM-A556B, ARM64, Android 16 |
| Android app | Andruino Flash `0.1.0`, versionCode `1`, ARM64 debug APK |
| Android build | JDK `17.0.12`, Android SDK 35, NDK `28.2.13676358`, CMake `3.22.1`, Gradle `8.13`, Kotlin `2.0.21` |
| AVRDUDE | Bundled build `8.3-20261026`, commit `9aa44d08`; config reports `8.3` |
| Termux Arduino CLI | `1.2.2`, run in Ubuntu proot |
| Arduino AVR core | `1.8.8` |
| megaTinyCore | `2.6.11` |
| Uno master | `arduino:avr:uno`, bootloader upload at 115,200 baud |
| Nano master | `arduino:avr:nano:cpu=atmega328old`, old bootloader upload at 57,600 baud |
| ATtiny1614 | `megaTinyCore:megaavr:atxy4`, 16 MHz internal clock |

## Exact reusable artifacts

| Artifact | Repository path / Termux path | SHA-256 |
|---|---|---|
| Termux CLI | `tools/andruino-flash` / `~/bin/andruino-flash` | `2110a6603d3e902358950795f9d4132b23e11bc6ecc6c27bb4c37850943cd28f` |
| Seven-node test driver | `comprehensive_test.sh` / `~/comprehensive_test_nano.sh` | `ecb89411497f106ffd1e2f1cd804a6f9f0787e5551dc716cd7342243427005d8` |
| Single-node Uno test driver | `comprehensive_test_uno_node1.sh` / `~/comprehensive_test_uno_node1.sh` | `53a3fb9fe3aee25c9058cfc53dd1d71b673995c794cbae7efde87454c4b9df3c` |
| Nine-point L298N test driver | `nine_point_l298_node1.sh` / `~/nine_point_l298_node1.sh` | `2ad2a26b6e4a400eb81e4219b15da00bbb593ac214e9797883a0f69b82037685` |
| L298N Node 1 firmware source | `andruino/attiny1614/L298NNode1/L298NNode1.ino` / `/storage/emulated/0/Download/andruino/attiny1614/L298NNode1/L298NNode1.ino` | `947c5fa158a42ec02ff80702d4c7ba997d8a7c34fd3c6428cf6a315a63659702` |
| L298N prompted hardware diagnostic | `comprehensive_test_l298_node1.sh` / `~/comprehensive_test_l298_node1.sh` | `f362ea30206ed2f06645ed89defc655cb71b6a48451883603a9810fc51813dad` |
| Installed debug APK | `releases/andruino-flash-debug.apk` | `7bd784f6f33aab5d48d1afab35f006c75c6347bbb658f62c2ae89c5fa97a1a5f` |
| Reference strict master HEX (hash reference) | `releases/uno-jtag2updi/uno-jtag2updi-strict.hex` | `19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d` |
| Nano-profile rebuild HEX (flash verified; bus failed) | `releases/nano-jtag2updi/jtag2updi-nano-old-bootloader.hex` | `8cd615fdae4d2e67c2ce5bc51669fda72df3b801a759ead9262d0223ba23b940` |

The test driver was copied to Termux and passed `bash -n`; its remote SHA-256
matched the repository file before the Nano test. For a fresh build/install, follow
[`REPRODUCING.md`](REPRODUCING.md), then copy the checked-in CLI and test driver
to the Termux paths above. Rebuild the strict source and upload that generated
HEX to reproduce the Nano result; the checked-in HEX above is only a hash
reference. The Nano-profile rebuild is retained as a failed comparison.

## Hardware test results

### Uno master — passed

On 2026-11-13, the Uno with a CH340 adapter (VID `1a86`, PID `7523`) discovered
nodes 1–7 and all seven answered PING. The comprehensive run rebuilt and
flashed each matching `BlinkNodeN.ino`, and AVRDUDE verified 6,140 flash bytes
for every node. The run reported 175 successful checks covering STATUS,
PING/VERSION, LED/BLINK, UPDI enable/disable, valve/motor state commands,
stop, motion status, encoder/angle, and mode/selection. It completed with all
protocol/command checks passing. The STATUS reply is deliberately compact, for
example `NODE 1 STATUS COMM V=OFF M=OFF L=OFF U=ON`, to reduce serial-buffer
pressure.

The test driver has SHA-256
`ecb89411497f106ffd1e2f1cd804a6f9f0787e5551dc716cd7342243427005d8`; the
Termux copy matched this hash before the Nano run.

The Uno test verifies software protocol and stored command state only. It does
not measure physical valve/motor movement, sensor readings, or electrical
isolation of UPDI.

### Uno master with one ATtiny1614 Node 1 — passed

On 2026-11-16, the then-current `comprehensive_test_uno_node1.sh` rebuilt the
archived strict-source Uno master to SHA-256
`19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`, flashed
it, and AVRDUDE verified all 15,216 bytes. It then discovered only Node 1,
flashed `BlinkNode1.ino`, and verified all 6,140 flash bytes. The script's
protocol/state checks passed, ending with:

```text
PASS: UNO master and single ATtiny1614 node 1 checks passed.
```

The test intentionally left the single Node 1 connected to the D5/D6 bus while
flashing the master. USB paths in the transcript are transient; use
`andruino-flash devices` to find the current path. If an old/incompatible node
responds with `ERR NODE USES 1 THROUGH 7` and prevents discovery, the verified
recovery was to flash `BlinkNode1.ino` directly with `flash-sketch` (without
`--node`) and then rerun the comprehensive script.

This is a firmware protocol/state test, not a physical sensor or actuator
test. `READ_ENCODER` returned `-999999` and `ANGLE` returned `-1`, the
`BlinkNode1` placeholder values. Valve and motor responses reflect logical
state only; no physical valve/motor movement, AS5600 readings, or UPDI
electrical isolation was validated by this run.

The separately checked-in AS5600 and L298N Node 1 sketches are extensions, not
part of this passing baseline. The AS5600 image was built and its 5,994 flash
bytes were read-back verified. Its initial reads timed out because the
megaTinyCore default I2C pins are PB1/PB0, while the sensor was wired to
PA1/PA2. After explicitly selecting the PA1/PA2 route with
`Wire.pins(PIN_PA1, PIN_PA2)`, the continuous reader returned changing valid
angles (including 2,948, 3,205, 2,955, 3,033, and 2,711 counts). The L298N
extension's nine-position cycle is recorded below.

### L298N + AS5600 Node 1 nine-position cycle — passed

On 2026-11-16, the updated strict-source Uno master was built with SHA-256
`da81995aad8792513af0e7d5a3aa28956d7c2c1abb465b91e2f9521ce31f96cd` and
AVRDUDE read-back verified all 15,648 bytes. `DISCOVER` returned only node 1;
the master mode response also reported `NODES 1`. The connected node reported
`ATTINY1614-L298N-AS5600-5`.

An initial run stopped at point 3 because the detailed `STATUS` reply grew to
96 characters at four-digit encoder counts, exceeding the master's 96-byte
buffer once space for its NUL terminator was included. Increasing the strict
master response buffer to 128 bytes fixed the failure; the same long `STATUS 1`
reply then passed.

The subsequent free-shaft cycle completed all nine unique forward stations,
issued a 500 ms valve ON/OFF pulse at each forward station, and returned
through stations 7 to 0 with the valve OFF. The largest observed station error
was 1 count (the test tolerance is 32). Final `DISCOVER` still returned only
node 1, and `STATUS`/`MOTION_STATUS` confirmed encoder count 1, `MOTION IDLE`,
motor OFF, and valve OFF. The motor was unloaded; this does not validate a
coupled mechanism or sustained operation.

That first completed cycle used the then-current shaft angle as point 0 and
reset the relative count. A subsequent run of the updated script completed
absolute-angle homing and the full forward/reverse cycle. Starting from the
previous absolute reading of 251, its 32-count forward probe established motor
direction; a 218-count forward move ended at raw angle 4095, one count from
zero and within the 8-count homing tolerance. The relative count at home was
`-708`, confirming it was not reset. The cycle then visited all nine forward
stations, returned through stations 7 to 0, and pulsed the valve at each
stopped station (17 pulses total). The largest observed station error was
5 counts. It ended at absolute angle 0 with motor and valve OFF.

Four subsequent startup attempts also passed homing, reaching raw angles 2, 1,
4094, and 4095 (1–2 counts from zero). The first three were canceled during
their forward sweeps. The fourth continued to a second complete cycle. It
started the sweep at raw angle 4095 (one count from zero), with encoder
point-zero count `-8900`, then returned to raw angle 0 with count `-8899`
(one count from target). All 17 valve pulses completed and the outputs ended
OFF. Its largest station error was 18 counts (about 1.58 degrees, or 3.96% of
one ninth-circle interval), within the 32-count position limit. Both completed
cycles used an unloaded/free shaft and do not validate a coupled mechanism,
sustained operation, or electrical isolation of UPDI.

### Nano master — passed with source-built strict image

A Nano-profile rebuild of the canonical source used
`arduino:avr:nano:cpu=atmega328old`, produced 13,106 bytes with 1,676 bytes of
global memory, and passed AVRDUDE read-back verification. That image did not
communicate with the nodes: DISCOVER timed out. It is retained above as a
failed comparison.

The working image was freshly built from the tracked strict source with
[`tools/build-uno-firmware.ps1`](../tools/build-uno-firmware.ps1). The generated
15,216-byte HEX had SHA-256
`19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`, matching
the checked-in release image. The build output was hashed on the phone and
used for upload; the checked-in HEX was a reference, not the upload input.
AVRDUDE used the Nano old-bootloader profile:

```sh
andruino-flash flash-platform --usb-device "$NANO_USB" nano "$MASTER_HEX"
```

The Nano old-bootloader profile used 57,600 baud; AVRDUDE verified all 15,216
bytes.

On 2026-11-28, the new Andruino `flash-sketch --strict-master` path was tested
end to end on the USB-C Nano. It compiled the transferred
`strict-source/jtag2updi.ino` using `build-strict-master.sh`, produced
`strict-source/jtag2updi.ino.hex` with the same SHA-256, and flashed that exact
generated file through the Nano's old-bootloader profile. AVRDUDE verified all
15,216 bytes. The Nano appeared at `/dev/bus/usb/001/003` during this run; that
USB path is transient. After upload, DISCOVER reported nodes 1–7 and PING for
each node returned PONG. The full comprehensive test was then run against
this same Nano master:

- all seven address-specific Blink sketches were reflashed, with 6,140 bytes
  read-back verified per node;
- all 175 checks across discovery, communication, status, version, LED/blink,
  UPDI enable/disable, valve/motor commands, stop, encoder/angle, and mode/
  selection passed.

Some node uploads logged non-fatal `BUS_RESTORE_WARN` messages because the
restore response exceeded the size limit. Subsequent protocol checks
succeeded, and the script ended with
`PASS: all seven nodes reflashed and all protocol/command checks passed.`
This is a protocol/state test, not a physical actuator or sensor test.

With the Nano at `/dev/bus/usb/001/014`, the comprehensive run then:

- discovered nodes 1–7 and passed initial PING for each;
- reflashed the matching `BlinkNode1.ino` through `BlinkNode7.ino`, with
  6,140 flash bytes read-back verified for each node;
- passed all 175 checks across STATUS, PING/VERSION, LED/BLINK, UPDI enable/
  disable, valve/motor commands, stop, motion status, encoder/angle, and
  mode/selection.

The script ended with `PASS: all seven nodes reflashed and all protocol/command
checks passed.` Afterward, a separate DISCOVER and two consecutive PING passes
for nodes 1–7 also passed. This confirms the source-built strict image works
on the Nano when uploaded with Nano's bootloader rate. It does not explain why
the separate Nano-profile rebuild differs or fails; rebuild the strict-source
package for reproducibility and use the archived HEX only as a hash reference.

As with the Uno run, the suite verifies firmware protocol and logical command
state only; it does not measure physical valve/motor movement or sensor output.

### USB-C Nano programmed through Uno ArduinoISP — passed

On 2026-11-28, the USB-C Nano was programmed with a fresh build of the strict
master using an Uno running the canonical ArduinoISP sketch. During this
session the Uno appeared at `/dev/bus/usb/001/011` and the Nano at
`/dev/bus/usb/001/012`; these USB paths are transient and must be rediscovered
after reconnecting. The boards used the standard ArduinoISP SPI wiring:
programmer D10 to target RESET, D11/MOSI to D11/MOSI, D12/MISO to D12/MISO,
D13/SCK to D13/SCK, and common ground. Both boards were USB-powered; their
5 V rails were not joined.

The Android ISP signature query was read-only and returned `1E950F` for the
Nano before writing. The strict image was freshly rebuilt from
`releases/uno-jtag2updi/strict-source` with
[`tools/build-uno-firmware.ps1`](../tools/build-uno-firmware.ps1), rather than
using an unrelated Nano-profile build:

```powershell
$out = Join-Path $env:TEMP ("strict-master-" + [guid]::NewGuid().ToString("N"))
.\tools\build-uno-firmware.ps1 `
  -SourceDirectory .\releases\uno-jtag2updi\strict-source `
  -OutputDirectory $out `
  -UseSketchEntry
Get-FileHash (Join-Path $out 'jtag2updi-fixed.hex') -Algorithm SHA256
```

The resulting 15,216-byte image had SHA-256
`19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`, matching
the archived known-good strict image. It was copied to Android shared storage
and re-hashed there before flashing. The Android command used the Uno's USB
adapter as the ArduinoISP programmer and `nano` as the target platform. The
uploader reported the expected target signature, completed chip erase, and
read back all 119 flash pages successfully. A post-flash signature query
again returned `1E950F`.

The ISP operation erases the Nano's existing sketch and bootloader; the
JTAG2UPDI master image is intended to run without the Arduino bootloader.
For this operation, the command was:

```sh
andruino-flash flash-platform --programmer arduinoisp \
  --isp-baud 19200 --yes --usb-device "$UNO_USB" nano "$MASTER_HEX"
```

The older direct USB bootloader attempt to upload ArduinoISP to the Uno had
compiled successfully but failed to synchronize (`resp=0x00`); it did not
program the Uno. The successful Nano ISP operation therefore depended on the
Uno already running ArduinoISP. A bootloader upload and an ArduinoISP-over-SPI
upload are different programming paths.

After flashing the Nano, the first discovery attempt found no nodes because
the Nano's D5/D6 connections to the communication/UPDI bus had not yet been
connected. Once those connections were restored, setting `MODE COMM` and
running `DISCOVER` returned nodes 1–7.

The repository `comprehensive_test.sh` was copied to Termux as
`~/comprehensive_test_nano.sh`; its SHA-256 matched
`ecb89411497f106ffd1e2f1cd804a6f9f0787e5551dc716cd7342243427005d8`. The full
run used the Nano USB path and:

- discovered nodes 1–7 and passed initial PING for each;
- reflashed the matching `BlinkNode1.ino` through `BlinkNode7.ino`, with
  6,140 flash bytes read-back verified for every node;
- passed all 175 checks across communication, status/version, LED/blink,
  UPDI enable/disable, logical valve/motor commands, stop, motion status,
  encoder/angle responses, and flash-mode node selection;
- restored COMM mode, selected node 1, and commanded all seven LEDs OFF.

The script exited successfully with 175 PASS lines and no FAIL lines. During
the Node 7 flash, it logged a `BUS_RESTORE_WARN` because the master's control
bus restore response exceeded the app's response-size limit. The subsequent
`MODE COMM` command succeeded and the test continued through all remaining
checks; this warning is recorded rather than treated as a passing verification
of that restore request.

No motors or valves were attached during this run. The MOTOR and VALVE tests
therefore verified only firmware command/state responses; no physical
actuation, sensors, or electrical isolation was validated.

### Nano bootloader restored; fresh source-built master uploaded over USB — passed

After the ISP and comprehensive-test run, the Nano's Arduino old bootloader
was restored through the Uno running ArduinoISP. The Nano signature was
`1E950F`; the installed image was Arduino AVR Boards core 1.8.8's
`ATmegaBOOT_168_atmega328.hex`, SHA-256
`947270356140fc43db70e0bf86dee020df5f2117d8fc0c303fbae76dff957876`.
The bootloader read-back verified all 1,950 bytes. Fuse read-back was LFUSE
`0xFF`, HFUSE `0xDA`, EFUSE `0xFD`; lock bits were `0x0F`.

The strict master was then rebuilt again from
`releases/uno-jtag2updi/strict-source` into a fresh temporary output directory
using [`tools/build-uno-firmware.ps1`](../tools/build-uno-firmware.ps1). The
generated `jtag2updi-fixed.hex` was 15,216 bytes and had SHA-256
`19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`.
That freshly generated file was copied to the phone as
`strict-master-rebuilt-20261128.hex`; the phone-side SHA-256 matched before
upload. The checked-in release HEX was not used as the upload input.

After disconnecting the ISP wiring and reconnecting the Nano USB, the fresh
build was uploaded through its restored serial bootloader:

```sh
andruino-flash flash-platform --usb-device /dev/bus/usb/001/003 nano \
  /storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-rebuilt-20261128.hex
```

The CLI selected `-c arduino -b 57600 -p m328p -D`; AVRDUDE read back and
verified all 15,216 bytes. A subsequent serial signature query returned
`1E950F`; `MODE COMM` and `DISCOVER` found nodes 1–7, and individual `PING 1`
through `PING 7` commands each returned the matching `NODE N PONG`. The
175-check comprehensive suite described above was completed before this final
bootloader-preserving re-upload; it was not rerun afterward.
