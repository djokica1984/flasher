# Reproducing the Andruino Flash setup

This guide covers a fresh checkout through compiling and flashing firmware to:

1. An Arduino Uno itself.
2. An Arduino Nano itself (ATmega328P, old bootloader).
3. An ATtiny1614 connected to an Uno running JTAG2UPDI.
4. An ATtiny1614 connected to a Nano running JTAG2UPDI.

The tested phone was a Samsung SM-A556B (ARM64). Commands assume Android
shared storage is `/storage/emulated/0/Download`, Termux is installed, and the
phone supports USB host/OTG. Substitute your own storage paths and currently
enumerated USB paths as needed.

## What runs where

- **Android app:** bundles AVRDUDE and uses Android USB-host APIs to open the
  selected USB-serial adapter. AVRDUDE receives the authorized USB file
  descriptor directly; it does not communicate through a Termux AVRDUDE,
  socket, PTY, or Java serial-data relay.
- **Termux:** provides the `andruino-flash` command and forwards operations to
  the app's foreground service.
- **Ubuntu proot in Termux:** runs Arduino CLI and the board cores to compile
  sketches. Arduino CLI is not inside the APK.
- **USB adapter path:** identifies the serial adapter Android has opened; it
  is not the selected AVR target. `--platform` chooses the target and matching
  compile/programming profile.

The app's native AVRDUDE backend is currently ARM64-only. It supports
USB-to-serial adapters recognized by `usb-serial-for-android` and does not
currently support programmers that require their own USB protocol, such as a
USBasp or Atmel ICE.

## Hardware prerequisites

- Android phone with USB host/OTG support.
- Powered USB-C OTG hub or adapter and data-capable USB cables.
- Uno and/or Nano with a supported USB-serial interface. The tested boards
  used CH340 devices (VID `1a86`, PID `7523`).
- For ATtiny1614, the selected Uno or Nano must first be programmed with
  JTAG2UPDI. Connect the ATtiny1614 to that programmer according to the
  JTAG2UPDI wiring instructions, with compatible target/programmer voltages
  and a common ground.

The JTAG2UPDI project warns that logic levels must be compatible and that the
UPDI pin on modern tinyAVR devices must not be assumed to tolerate high-voltage
programming. Read the upstream project's wiring and safety notes before
connecting hardware:
[ElTangas/jtag2updi](https://github.com/ElTangas/jtag2updi).

## 1. Build and install the Android app

This step is only needed if installing from source; if the debug APK is
already installed, continue to Termux setup.

On a Windows build computer, install:

- Android Studio and Android SDK Platform 35.
- Android NDK `28.2.13676358`.
- CMake `3.22.1`.
- 64-bit JDK 17.
- Android SDK Platform Tools (`adb`).

Clone and build from PowerShell:

```powershell
git clone https://github.com/djokica1984/flasher.git
Set-Location flasher
.\gradlew.bat :app:assembleDebug
```

The ARM64 debug APK is:

```text
app\build\outputs\apk\debug\app-debug.apk
```

Enable Developer Options and USB debugging on the phone, connect it to the PC,
approve the phone's ADB authorization dialog, and install:

```powershell
adb devices -l
adb install -r app\build\outputs\apk\debug\app-debug.apk
```

Disconnect the phone from the PC, attach the USB OTG hub and serial adapter(s),
then launch **Andruino Flash**. Tap **Grant all-files access** and enable the
permission in Android Settings. This allows the Termux command to access
firmware under shared storage and write operation logs. Tap **Authorize USB
device** for a connected adapter.

Android USB authorization is managed per attached USB device/connection. A
different adapter, a reconnect, or an Android permission reset can cause a new
authorization prompt. Approve it when it appears during a CLI command. Do not
assume one approval permanently authorizes every adapter.

## 2. Install Termux and prepare storage

Install Termux from F-Droid or the official Termux GitHub releases. Use one
installation source consistently; do not mix Termux or Termux add-ons from
different sources. In Termux:

```sh
pkg update
pkg upgrade
pkg install proot-distro git coreutils findutils gawk
termux-setup-storage
mkdir -p ~/bin
```

Approve Termux's Android storage permission. Confirm the shared Download
directory is available:

```sh
ls -ld ~/storage/downloads
ls /storage/emulated/0/Download
```

Install Ubuntu in proot and its prerequisites:

```sh
proot-distro install ubuntu
proot-distro login ubuntu -- bash -lc \
  'apt update && apt install -y ca-certificates curl'
```

## 3. Install Arduino CLI and board packages

Install Arduino CLI `1.2.2` in Ubuntu proot (the version used in the tested
phone environment):

```sh
proot-distro login ubuntu -- bash -lc \
  'curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=/usr/local/bin sh -s 1.2.2'
```

Add the megaTinyCore index used by this setup and install the board cores:

```sh
proot-distro login ubuntu -- bash -lc '
  arduino-cli version
  arduino-cli config init
  arduino-cli config add board_manager.additional_urls \
    https://drazzy.com/package_drazzy.com_index.json
  arduino-cli core update-index
  arduino-cli core install arduino:avr@1.8.8
  arduino-cli core install megaTinyCore:megaavr@2.6.11
  arduino-cli core list
'
```

Verified core versions are Arduino AVR `1.8.8` and megaTinyCore `2.6.11`.
Package indexes can change; if the pinned megaTinyCore version is no longer
available, install the available compatible version, record it, and compare
the compiled output with the reference build results below.

Confirm the CLI is available in the proot:

```sh
proot-distro login ubuntu -- arduino-cli version
proot-distro login ubuntu -- arduino-cli core list
```

The build helper invokes Arduino CLI with
`proot-distro login ubuntu -- arduino-cli`. Keep the `.ino` source and generated
HEX files in storage that both Termux and the proot can access.

## 4. Install the Termux command

From the PC checkout, push the helper to shared Downloads:

```powershell
adb push tools/andruino-flash /sdcard/Download/andruino-flash
```

In Termux, install it in `~/bin` and add that directory to the shell `PATH`:

```sh
cp ~/storage/downloads/andruino-flash ~/bin/andruino-flash
chmod 700 ~/bin/andruino-flash
grep -q 'HOME/bin' ~/.bashrc || echo 'export PATH="$HOME/bin:$PATH"' >> ~/.bashrc
source ~/.bashrc
```

Optionally copy the sample sketches committed in this repository:

```powershell
adb push andruino /sdcard/Download/
```

The committed samples include Blink300 and Blink3000 for Uno, Nano, and
ATtiny1614. The earlier Blink1000/Blink200 examples are part of the existing
phone sketch tree but are not required for this guide.

### Shared JTAG2UPDI firmware

The strict-source tree now builds the VDD-enabled Nano/Uno master. The archived
HEX remains the earlier baseline, without VDD telemetry. Do not mix their HEX
files or hashes:

- The archived baseline image is
  `releases/uno-jtag2updi/uno-jtag2updi-strict.hex`, SHA-256
  `19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`. This
  image does not support VDD queries or forward the bounded `MOVE` commands
  required by the L298N cycle.
- The previous VDD-only image was built from
  `releases/uno-jtag2updi/strict-source/`; SHA-256
  `3b97508d0213d95344d9718228f83e563f4542221061edda233b44a9890a8744`. It
  adds `VDD MASTER` and `VDD <node>` queries.
- The previous response-matching VDD/MOVE image SHA-256 is
  `be483da1637665e04e9f4c629ec77b2f0414f53f0db446626502424a07fd115a`. It
  validates MOVE acknowledgements by token and uses a 128-byte node-response
  buffer. It was flashed to the Nano and 17,030 bytes were read-back verified.
  The current source retains those fixes, increases the existing MOVE bound to
  2048 counts, and raises the bounded-move timeout to 60 seconds. Its image
  SHA-256 is
  `3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`. Its
  active-node set follows the persisted selected node, so single-node mode
  and selection commands do not wait on absent slave addresses.
  This extends the existing MOVE command only; it adds no bus command or
  communication path.
- The task-specific Uno image is built from
  `$ROOT/uno/uno-jtag2updi-strict` with `build-strict-master.sh`. Its SHA-256
  is `da81995aad8792513af0e7d5a3aa28956d7c2c1abb465b91e2f9521ce31f96cd`;
  it includes bounded `MOVE` forwarding and the larger response buffer needed
  by the L298N test. Use it on the Uno, not the Nano.
- Do not substitute the ordinary Arduino CLI build from
  `$ROOT/uno/jtag2updi`; it is not either verified image.

The strict-source tree originated from the source recovered from Git commit
`7f03242c41dd08c5216a8ef515b590b8dcf54cbe` and now includes VDD telemetry.
To reproduce the current image on Windows with Arduino AVR Boards `1.8.8` and
AVR-GCC `7.3.0-atmel3.6.1-arduino7`, run from the repository root in
PowerShell:

```powershell
$output = Join-Path $env:TEMP ("strict-source-" + [guid]::NewGuid().ToString("N"))
.\tools\build-uno-firmware.ps1 `
  -SourceDirectory ".\releases\uno-jtag2updi\strict-source" `
  -OutputDirectory $output `
  -UseSketchEntry
Get-FileHash (Join-Path $output "jtag2updi-fixed.hex") -Algorithm SHA256
```

The current expected SHA-256 is
`3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`.
The archived baseline HEX retains its earlier SHA-256,
`19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`.
The Termux Arduino CLI build does not reproduce this image; do not substitute
it when rebuilding the strict master firmware. The upstream snapshot's
`jtag2updi.ino` was empty; it now contains a small entry wrapper that includes
the existing `jtag2updi.cpp`. `-UseSketchEntry` makes the custom builder compile
that wrapper in place of `jtag2updi.cpp`, while compiling the remaining C++
files and Arduino core as before. The added VDD command intentionally changes
the generated HEX from the archived baseline. The generic `flash-sketch`
Arduino CLI path is not a replacement for this custom build.

For every source-based flash, use the HEX produced by that build. AVRDUDE
accepts a HEX for programming, so the subsequent `flash-platform` command is
expected; it must point to the just-built output, not the checked-in reference
HEX. For example, transfer and hash-check the generated output:

```powershell
$termuxHost = 'TERMUX_USER@TERMUX_HOST'
$remoteHex = "${termuxHost}:/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex"
scp -P 8022 (Join-Path $output "jtag2updi-fixed.hex") $remoteHex
```

```sh
MASTER_HEX=/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex
echo "3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86  $MASTER_HEX" | sha256sum -c -
```

### Compile and flash the strict `.ino` through Andruino Flash

The Andruino CLI's `flash-sketch --strict-master` mode invokes the strict
source builder in Ubuntu proot, verifies the generated HEX hash, then passes
that same generated file to the flasher. Copy the complete source directory
(including `build-strict-master.sh`) and the updated CLI script to Android:

```powershell
$termuxHost = 'TERMUX_USER@TERMUX_HOST'
scp -P 8022 -r .\releases\uno-jtag2updi\strict-source `
  "${termuxHost}:/storage/emulated/0/Download/andruino/uno/"
scp -P 8022 .\tools\andruino-flash `
  "${termuxHost}:/storage/emulated/0/Download/andruino-flash"
```

Then run this in Termux, replacing the USB path with the current Nano path
reported by `andruino-flash devices`:

```sh
AF=/storage/emulated/0/Download/andruino-flash
bash "$AF" devices
STRICT_SOURCE=/storage/emulated/0/Download/andruino/uno/strict-source
NANO_USB=/dev/bus/usb/001/REPLACE_WITH_NANO_PATH
bash "$AF" flash-sketch --strict-master --platform nano \
  --usb-device "$NANO_USB" "$STRICT_SOURCE/jtag2updi.ino"
```

The command builds `jtag2updi.ino.hex` beside the source, requires SHA-256
`3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`, and
flashes that exact file. This Nano bootloader upload preserves the bootloader.
For Uno-as-ISP programming instead, add
`--programmer arduinoisp --isp-baud 19200 --yes` and set `--usb-device` to the
Uno's path; ISP chip erase removes the Nano bootloader.

For the full seven-node Nano test after flashing the source master, run the
existing Termux comprehensive script. This reflashes each node's address-
specific Blink sketch before running its protocol checks:

```sh
bash "$AF" startup --usb-device "$NANO_USB" --mode COMM
andruino-flash() { bash "$AF" "$@"; }
export -f andruino-flash
bash "$HOME/comprehensive_test_nano.sh" "$NANO_USB"
```

The script tests firmware protocol and command state; it does not verify
physical actuator movement or sensor readings.

## 5. Sketch layout and board profiles

Arduino CLI expects a sketch directory and its main `.ino` to have the same
name. For example:

```text
/storage/emulated/0/Download/andruino/uno/Blink300/Blink300.ino
/storage/emulated/0/Download/andruino/uno/uno-jtag2updi-strict/uno-jtag2updi-strict.ino
/storage/emulated/0/Download/andruino/attiny1614/Blink3000/Blink3000.ino
```

The helper's target profiles:

| `--platform` | Arduino CLI FQBN | AVRDUDE configuration |
|---|---|---|
| `uno` | `arduino:avr:uno` | `-c arduino -b 115200 -p m328p` |
| `nano` | `arduino:avr:nano:cpu=atmega328old` | `-c arduino -b 57600 -p m328p` |
| `attiny1614` | `megaTinyCore:megaavr:atxy4` | `-c jtag2updi -b 115200 -p t1614` |

For ATtiny1614, the helper also sets the Arduino IDE-matched build options:

```text
chip=1614,clock=16internal,bodvoltage=1v8,bodmode=disabled,
eesave=enable,millis=enabled,startuptime=8,wiremode=mors,
printf=default,PWMmux=default,attach=allenabled,
WDTtimeout=disabled,WDTwindow=disabled
```

This uses the non-Optiboot `atxy4` profile and reserves the full 16 KB flash
for the application. The helper programs the megaTinyCore 16 MHz internal-clock
fuses together with the flash image. Do not omit this fuse step: AVRDUDE flash-only
writes will leave a new ATtiny running at its factory oscillator setting, while
the UART code in the HEX is compiled for 16 MHz, producing invalid 2400-baud
communication. The ATtiny1614 fuse image is: fuse0=`0x00`, fuse1=`0x00`,
fuse2=`0x01`, fuse5=`0xC6`, fuse6=`0x04`, fuse7=`0x00`, fuse8=`0x00`.

## 6. Identify the USB adapters

Connect the adapters to the phone in USB host mode and run:

```sh
andruino-flash devices
```

Example:

```text
USB_DEVICE path=/dev/bus/usb/001/008 VID=1a86 PID=7523 ...
USB_DEVICE path=/dev/bus/usb/001/009 VID=1a86 PID=7523 ...
```

The paths are temporary and can change after reconnecting. Commands can omit
`--usb-device` when exactly one supported serial adapter is connected; the app
selects that adapter from the current device list. If a previously saved path
is supplied but is stale, the app reselects the sole supported adapter and
reports the replacement. With multiple supported adapters connected, selection
remains explicit: run `andruino-flash devices` and pass the current path.

When both adapters are connected, record their current paths in shell
variables:

```sh
UNO_USB=/dev/bus/usb/001/008
NANO_USB=/dev/bus/usb/001/009
ROOT=/storage/emulated/0/Download/andruino
```

The path belongs to the USB adapter, not an Arduino board identity. Both
tested boards use identical CH340 VID/PID values, so VID/PID alone cannot tell
Uno from Nano. Verify a suspected board with a read-only AVR signature request
at the correct bootloader baud:

```sh
andruino-flash run --usb-device "$UNO_USB" -- \
  -c arduino -b 115200 -p m328p -U signature:r:-:h
andruino-flash run --usb-device "$NANO_USB" -- \
  -c arduino -b 57600 -p m328p -U signature:r:-:h
```

An ATmega328P should report `0x1e,0x95,0x0f`. If more than one supported
adapter is attached, always pass `--usb-device`; the app rejects ambiguous
selection rather than guessing. Android may request authorization for each
adapter.

## 7. Build and flash each device

`--platform` is the target board/profile. `--usb-device` is the adapter the
app opens. These are deliberately independent:

- To program the Uno MCU, select `--platform uno` and the Uno USB path.
- To program the Nano MCU, select `--platform nano` and the Nano USB path.
- To program an ATtiny connected to an Uno, first flash JTAG2UPDI onto the
  Uno, then select `--platform attiny1614` with the Uno USB path.
- To program an ATtiny connected to a Nano, first flash JTAG2UPDI onto the
  Nano, then select `--platform attiny1614` with the Nano USB path.

### Nano as ISP programmer

The Android CLI can send STK500v1 directly over the selected USB-serial
adapter, bypassing AVRDUDE. Use `--platform` for the target MCU and
`--usb-device` for the Nano running ArduinoISP. The standard ArduinoISP sketch
uses 19200 baud:

```sh
# Read the target signature without writing flash.
andruino-flash signature --programmer arduinoisp --isp-baud 19200 \
  --usb-device "$NANO_USB"

# Flash a compiled Uno HEX through the Nano's SPI wiring.
andruino-flash flash-platform --programmer arduinoisp --isp-baud 19200 --yes \
  --usb-device "$NANO_USB" uno "$ROOT/uno/Blink300/Blink300.ino.hex"

# Or build a sketch and flash it through the same programmer.
andruino-flash flash-sketch --platform uno --programmer arduinoisp \
  --isp-baud 19200 --yes --usb-device "$NANO_USB" \
  "$ROOT/uno/Blink300/Blink300.ino"

# Fixed 100 ms on / 100 ms off Uno LED test through the Nano ISP programmer.
andruino-flash flash-sketch --platform uno --programmer arduinoisp \
  --isp-baud 19200 --yes --usb-device "$NANO_USB" \
  "$ROOT/uno/Blink100ms/Blink100ms.ino"
```

This mode currently supports Uno and Nano ATmega328P targets only. It checks
the target signature (`1E950F`), programs and reads back each affected flash
page, and requires `--yes` because STK500 chip erase clears the bootloader.
EEPROM may also be erased depending on the target's EESAVE fuse; fuses are not
programmed. The Android app must have USB permission and shared-storage access
to the HEX file. The default `avrdude` programmer path and the existing
ATtiny1614 UPDI path are unchanged.

### Using an Uno running ArduinoISP to program the Nano master

This is the recovery route used when the USB-C Nano's serial bootloader upload
is unavailable. The Uno is the ISP programmer; the Nano is the ATmega328P
target. ArduinoISP must already be running on the Uno. Wire the boards as
follows:

| Uno programmer | Nano target |
|---|---|
| D10 | RESET |
| D11/MOSI | D11/MOSI |
| D12/MISO | D12/MISO |
| D13/SCK | D13/SCK |
| GND | GND |

Power both boards over USB; do not connect their 5 V rails together. Refresh
USB paths after every reconnect. CH340 VID/PID values do not identify which
adapter is the Uno or Nano, so label them from the `devices` output and the
physical connections:

```sh
andruino-flash devices
UNO_USB=/dev/bus/usb/001/011
NANO_USB=/dev/bus/usb/001/012
```

The paths above are only the values from the 2026-11-28 run. For the ISP
commands, use the updated Andruino Flash CLI that supports
`--programmer arduinoisp`; the older Termux `~/bin/andruino-flash` copy used
for bus tests may not have this option. The session used the updated copy at
`/storage/emulated/0/Download/andruino-flash-arduinoisp`, invoked with `bash`
(do not source it with `.`):

```sh
AF=/storage/emulated/0/Download/andruino-flash-arduinoisp
bash "$AF" signature --programmer arduinoisp --isp-baud 19200 \
  --usb-device "$UNO_USB"
```

Proceed only when the response is `ISP_SIGNATURE 1E950F`. This query reads the
Nano's signature through the Uno and does not erase or write it.

Build the current VDD-enabled master source on Windows. Do not use a generic
Arduino CLI Nano build as a replacement; use the custom builder's
`-UseSketchEntry` mode to compile the reconstructed `.ino` wrapper:

```powershell
$out = Join-Path $env:TEMP ("strict-master-" + [guid]::NewGuid().ToString("N"))
.\tools\build-uno-firmware.ps1 `
  -SourceDirectory .\releases\uno-jtag2updi\strict-source `
  -OutputDirectory $out `
  -UseSketchEntry
$masterHex = Join-Path $out 'jtag2updi-fixed.hex'
Get-FileHash $masterHex -Algorithm SHA256
```

The required SHA-256 is
`3b97508d0213d95344d9718228f83e563f4542221061edda233b44a9890a8744`. Copy
that exact HEX to Android shared storage, then verify it there before writing:

```powershell
$termuxHost = 'TERMUX_USER@TERMUX_HOST'
$remoteHex = "${termuxHost}:/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex"
scp -P 8022 $masterHex $remoteHex
```

```sh
MASTER_HEX=/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex
echo "3b97508d0213d95344d9718228f83e563f4542221061edda233b44a9890a8744  $MASTER_HEX" | sha256sum -c -
bash "$AF" flash-platform --programmer arduinoisp \
  --isp-baud 19200 --yes --usb-device "$UNO_USB" nano "$MASTER_HEX"
```

The uploader checks the target signature again, chip-erases the Nano, writes
the image, and reads back every affected flash page. `--yes` acknowledges the
erase. The Nano's existing sketch and bootloader are replaced; this strict
JTAG2UPDI image is intended to run without the Arduino bootloader. In the
verified run, all 119 pages were verified and a post-flash signature query
again returned `1E950F`.

The default Uno command
`flash-sketch --platform uno --usb-device "$UNO_USB" ArduinoISP.ino` uses the
Uno's serial bootloader; it is not the same as ArduinoISP-over-SPI. In the
recorded session, that serial upload compiled the canonical sketch but did
not synchronize (`resp=0x00`), so it wrote nothing. The Uno had to be running
ArduinoISP before it could program the Nano over SPI.

### Restore the Nano bootloader and upload a fresh source build

The strict JTAG2UPDI master does not include an Arduino bootloader. To restore
normal Nano USB uploads, keep the Uno running ArduinoISP and connected to the
Nano over the SPI wiring above. The tested Nano was an ATmega328P with
signature `1E950F`. Its bootloader was restored from Arduino AVR Boards core
`1.8.8` using the Nano **old bootloader** image
`bootloaders/atmega/ATmegaBOOT_168_atmega328.hex` (SHA-256
`947270356140fc43db70e0bf86dee020df5f2117d8fc0c303fbae76dff957876`), with
LFUSE `0xFF`, HFUSE `0xDA`, EFUSE `0xFD`, and final lock bits `0x0F`.

On Windows, locate and hash-check the core's bootloader file, then copy it to
Android shared storage:

```powershell
$bootloader = Join-Path $env:LOCALAPPDATA `
  'Arduino15\packages\arduino\hardware\avr\1.8.8\bootloaders\atmega\ATmegaBOOT_168_atmega328.hex'
Get-FileHash $bootloader -Algorithm SHA256
$termuxHost = 'TERMUX_USER@TERMUX_HOST'
scp -P 8022 $bootloader `
  "${termuxHost}:/storage/emulated/0/Download/ATmegaBOOT_168_atmega328.hex"
```

With `UNO_USB` set to the Uno's current USB path, the bundled AVRDUDE writes
the bootloader through ArduinoISP at 19,200 baud:

```sh
BOOTLOADER_HEX=/storage/emulated/0/Download/ATmegaBOOT_168_atmega328.hex
echo "947270356140fc43db70e0bf86dee020df5f2117d8fc0c303fbae76dff957876  $BOOTLOADER_HEX" | sha256sum -c -
andruino-flash run --usb-device "$UNO_USB" -- \
  -c stk500v1 -b 19200 -p m328p -e \
  -U lfuse:w:0xFF:m -U hfuse:w:0xDA:m -U efuse:w:0xFD:m \
  -U flash:w:"$BOOTLOADER_HEX":i -U lock:w:0x0F:m
```

The verified write read back the 1,950-byte bootloader and reported fuses
`FF/DA/FD` and lock bits `0F`. Disconnect the ISP wiring after programming.
Then build the strict master again from the tracked source using the
`Shared JTAG2UPDI firmware` steps above, transfer that newly generated HEX,
and verify its SHA-256 on the phone. Refresh `NANO_USB` with
`andruino-flash devices`, then upload the generated file through the Nano's
serial bootloader:

```sh
NANO_USB=/dev/bus/usb/001/003
MASTER_HEX=/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex
andruino-flash flash-platform --usb-device "$NANO_USB" nano "$MASTER_HEX"
```

The Nano old-bootloader profile selects 57,600 baud and AVRDUDE's `-D` option,
so this upload writes the just-built master without erasing the bootloader.
The verified upload read back all 15,216 bytes. It was rebuilt from source
immediately before uploading; the checked-in release HEX was only a hash
reference and was not the upload input.

If the Uno bootloader does not respond, ArduinoISP can itself be installed
over ISP from another board already running ArduinoISP. With the Nano as that
temporary programmer, connect Nano D10 to Uno RESET, verify the Uno signature,
and use the same `flash-sketch --platform uno --programmer arduinoisp` path
with the Arduino IDE's bundled canonical ArduinoISP example. Reverse the D10
wire afterward so Uno D10 controls Nano RESET for programming the Nano master.

### Nano serial LED command test

The `NanoMasterBlink` test sketch uses the Nano's built-in LED, blinks at 1 Hz
by default, and accepts `BLINK <Hz>` (0.1–20.0 Hz), `ON`, `OFF`, `STATUS?`,
and `HELP` over USB serial. Upload it directly through the Nano bootloader:

```sh
NANO_USB=/dev/bus/usb/001/002
andruino-flash flash-sketch --platform nano --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/andruino/nano/NanoMasterBlink/NanoMasterBlink.ino
andruino-flash serial --usb-device "$NANO_USB" --baud 115200 "BLINK 2"
```

The direct AVRDUDE upload preserves the Nano bootloader but replaces the
ArduinoISP sketch. Restore ArduinoISP before using this Nano to program
another board over SPI.

### Uno and the ATtiny connected to it

```sh
# Flash a blink sketch to the Uno MCU.
andruino-flash flash-sketch --platform uno --usb-device "$UNO_USB" \
  "$ROOT/uno/Blink300/Blink300.ino"

# Flash the archived baseline strict master (copied in section 4).
MASTER_HEX=/storage/emulated/0/Download/uno-jtag2updi-strict.hex
echo "19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d  $MASTER_HEX" | sha256sum -c -
andruino-flash flash-platform --usb-device "$UNO_USB" uno "$MASTER_HEX"
andruino-flash flash-sketch --platform attiny1614 --node 1 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode1/BlinkNode1.ino"
```

### Nano and the ATtiny connected to it

```sh
# Flash a blink sketch to the Nano MCU.
andruino-flash flash-sketch --platform nano --usb-device "$NANO_USB" \
  "$ROOT/nano/Blink3000/Blink3000.ino"

# Rebuild the current VDD/MOVE strict source as described above, then copy that HEX here.
MASTER_HEX=/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex
echo "3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86  $MASTER_HEX" | sha256sum -c -
andruino-flash flash-platform --usb-device "$NANO_USB" nano "$MASTER_HEX"
andruino-flash flash-sketch --platform attiny1614 --node 1 --usb-device "$NANO_USB" \
  "$ROOT/attiny1614/Blink3000/Blink3000.ino"
```

**Important:** flashing a Blink sketch onto an Uno or Nano replaces the
JTAG2UPDI firmware. For this verified system, restore the Uno using the
strict-source builder and hash-checked HEX above; do not substitute a standard
`flash-sketch` build of `jtag2updi.ino`. Use `flash-sketch --strict-master`
with the recovered strict-source package for the Android build-and-flash path.

`flash-sketch` compiles the given source and flashes the resulting HEX beside
it. For example, a sketch can be outside the named platform folders as long as
the source filename matches its sketch directory; pass `--platform`
explicitly:

```sh
andruino-flash flash-sketch --platform attiny1614 \
  --node 1 \
  --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/my-sketches/Blink/Blink.ino
```

For an ATtiny1614, `--node N` puts the master in FLASH mode and selects node
`N` before programming. Without `--node`, select the target first with
`andruino-flash bus ... MODE FLASH` and `SELECT N`; the app verifies that the
requested node matches the master's saved selection before enabling its UPDI
gate. This prevents accidentally programming a different node.

To compile without flashing:

```sh
andruino-flash build --platform attiny1614 \
  /storage/emulated/0/Download/my-sketches/Blink/Blink.ino
```

To flash a prebuilt HEX instead, specify the same target and adapter:

```sh
andruino-flash flash-platform --usb-device "$UNO_USB" uno \
  "$ROOT/uno/Blink300/Blink300.ino.hex"
andruino-flash flash-platform --usb-device "$NANO_USB" nano \
  "$ROOT/nano/Blink3000/Blink3000.ino.hex"
andruino-flash flash-platform --node 1 --usb-device "$NANO_USB" attiny1614 \
  "$ROOT/attiny1614/Blink3000/Blink3000.ino.hex"
```

For batch operations, put these commands in a shell script and run it from
Termux. Review the board order: each `flash-sketch` invocation writes to the
selected board immediately.

## 8. Uno/Nano control bus for seven ATtiny1614 nodes

The verified bus firmware supports either the **Uno or classic Nano
JTAG2UPDI master** and up to seven ATtiny1614 nodes. The recorded full test
passed on both boards with the archived baseline master. The previous
VDD/MOVE strict-source image was hardware-tested with one ATtiny1614 node;
this was not a rerun of the full seven-node test. An earlier angle read
returned 1007, and the latest safe angle query also returns 1007. The latest
response-matching master update is flashed and read-back verified, and the
updated Android bridge is installed. However, `DISCOVER` times out with a
partial `,1` response and `MODE COMM` returns `ERR MODE USE COMM OR FLASH`.
No actuator cycle has been completed. A separate
Nano-profile rebuild of a different source tree did not communicate; see the
[verified baseline](VERIFIED_BASELINE.md).
Connect master D5 to each node's PB3/RX signal through its own
1 kOhm series resistor; connect each node's PB2/TX signal to the same bus
through its own 1 kOhm series resistor. Use the pinout for your exact ATtiny
package or breakout board to locate PB3 and PB2; do not rely on package pin
numbers from an example. Connect all grounds together.
For an indicator LED wired from VDD through a current-limiting resistor to
PA5, the output is active-low: PA5 LOW lights the LED, and PA5 HIGH turns it
off. In FLASH mode the selected node LED is solid ON and the other is OFF.
On the standard 14-pin ATtiny1614 package, the node bus uses PB3/RX and PB2/TX
(physical pins 6/7), and the active-low LED uses PA5 (physical pin 3). PB0
(physical pin 9) is the inverted electrical level of PA5 only in FLASH mode:
PB0 is HIGH while PA5 is LOW (LED lit), and PB0 is LOW while PA5 is HIGH (LED off).
Treat PB0 as a logic output; do not
connect it directly to the UPDI bus.
`STATUS` reports mode plus valve (`V`), motor (`M`), LED (`L`), and UPDI (`U`)
states in a compact form; for example, `NODE 1 STATUS COMM V=OFF M=OFF
L=OFF U=ON`. The LED value confirms the node's logic but does not measure the
physical pin voltage.
The updated node firmware identifies itself as
`ANDRUINO-ATTINY1614-BUS-4` with the `VERSION` command.
Install node firmware from `attiny1614/BlinkNode1` through `BlinkNode7`. Each
sketch uses the shared
`attiny1614/libraries/AndruinoBusNode` library; keep the `libraries` directory
under `$ROOT/attiny1614` so the Termux build helper can find it.

The master uses D5 at 2400 baud and the Android app sends control
requests to the master's USB serial adapter at 19200 baud. Because JTAG2UPDI
provides its own `main()` instead of Arduino's normal core startup, the master
initializes the Arduino millisecond timer and enables interrupts only while
processing a bus command. This supports SoftwareSerial reception without
leaving periodic interrupts enabled during UPDI programming. Install the
current VDD-enabled strict-source master built as described above, plus all
seven updated node sketches:

```sh
MASTER_HEX=/storage/emulated/0/Download/andruino/uno/ArduinoISP/strict-master-source-build.hex
echo "3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86  $MASTER_HEX" | sha256sum -c -
andruino-flash flash-platform --usb-device "$UNO_USB" uno "$MASTER_HEX"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode1/BlinkNode1.ino"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode2/BlinkNode2.ino"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode3/BlinkNode3.ino"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode4/BlinkNode4.ino"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode5/BlinkNode5.ino"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode6/BlinkNode6.ino"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode7/BlinkNode7.ino"
```

Use the same commands with the USB path for whichever master is connected:

```sh
MASTER_USB="$UNO_USB"   # set to "$NANO_USB" when using the Nano
andruino-flash bus --usb-device "$MASTER_USB" PING 1
andruino-flash bus --usb-device "$MASTER_USB" STATUS 2
andruino-flash bus --usb-device "$MASTER_USB" VERSION 1
andruino-flash bus --usb-device "$MASTER_USB" BLINK 2 200
andruino-flash bus --usb-device "$MASTER_USB" BLINK 1 1000
andruino-flash bus --usb-device "$MASTER_USB" PING 3
andruino-flash bus --usb-device "$MASTER_USB" SELECT 1
andruino-flash bus --usb-device "$MASTER_USB" SELECT 3
andruino-flash bus --usb-device "$MASTER_USB" MODE COMM
andruino-flash bus --usb-device "$MASTER_USB" MODE FLASH

# Read the master and every discovered node's estimated supply voltage.
andruino-flash voltages --usb-device "$MASTER_USB"
# Or read one device directly.
andruino-flash bus --usb-device "$MASTER_USB" VDD MASTER
andruino-flash bus --usb-device "$MASTER_USB" VDD 1
```

`VDD` reports estimated millivolts at the MCU's VDD pin: the Nano uses its
nominal 1.1 V bandgap, while ATtiny1614 uses megaTinyCore's internal-reference
measurement. Internal-reference and ADC tolerances vary by device, so compare
against a multimeter if absolute accuracy matters. These readings do not
measure voltage upstream of a board regulator. Reflash the current strict
master source and the shared `AndruinoBusNode` sketches before using the
queries; the archived baseline HEX does not implement them.

### VDD telemetry hardware check

On 2026-11-29, the VDD-enabled strict-source master was flashed to the Nano
from source, and AVRDUDE verified 15,606 flash bytes. The updated
`BlinkNode1.ino` was compiled with the shared VDD-enabled library and flashed
through the master's direct D6-to-UPDI connection; AVRDUDE verified 6,330
flash bytes. In the single-node setup, `voltages` discovered Node 1 and
reported `MASTER VDD 5068 mV` and `NODE 1 VDD 5081 mV`.

Repeated Node 1 estimates later ranged from 4692 to 5031 mV. Since these are
uncalibrated internal-reference estimates, that spread does not establish that
the physical supply varied by the same amount. Confirm the voltage at the
ATtiny's VDD and GND pins with a multimeter if the actual rail stability or
absolute value matters.

`MODE FLASH` sets the master and all installed nodes to system-wide FLASH mode;
`MODE COMM` sets them back to communication mode. These mode commands
are sent individually to each addressed node to avoid multiple simultaneous
replies on the half-duplex bus. `SELECT 1` through `SELECT 7` informs every
installed node of the chosen target. Each node records whether its own
address matches the selection, while all remain in the current system mode.
Install and flash firmware for each connected node before using system-mode
or selection commands: the master iterates over active node addresses 1–7, so
an absent active node causes those commands to report an error. For example:

```sh
# Enter system-wide flash mode, then select node 1.
andruino-flash bus --usb-device "$MASTER_USB" MODE FLASH
andruino-flash bus --usb-device "$MASTER_USB" SELECT 1
andruino-flash bus --usb-device "$MASTER_USB" STATUS 1
andruino-flash bus --usb-device "$MASTER_USB" STATUS 2
andruino-flash bus --usb-device "$MASTER_USB" STATUS 3

# After manually moving UPDI to a target, select that node before flashing.
andruino-flash bus --usb-device "$MASTER_USB" SELECT 2
andruino-flash bus --usb-device "$MASTER_USB" SELECT 3

# Exit flash mode only when the system should resume normal operation.
andruino-flash bus --usb-device "$MASTER_USB" MODE COMM
```

In FLASH mode, all nodes should report `MODE FLASH`; the selected
node reports `SELECTION SELECTED`, and the others report
`SELECTION NOT_SELECTED`. The selected node's LED is solid ON and the other
nodes' LEDs are OFF. In COMM mode, each node's LED follows its configured blink
intervals. `PING`, `STATUS`, `VERSION`, and mode/selection control remain
available while in FLASH mode; blink changes are only accepted while the
addressed node is in COMM mode.

The master and nodes persist system mode and selection in EEPROM, so programming
or resetting a selected node does not silently put it back in COMM mode or
forget which target was selected. Each command prints the master response as
`BUS_RESPONSE ...`; absent nodes or malformed commands return an error. The
master retries each addressed bus request up to three times and ignores stale or
other-node response lines. The Android service allows up to twenty seconds for a
command response. It validates each response against the issued command;
unrelated or stale lines are discarded and cannot produce a false success.

**These are software states only, not UPDI electrical isolation or a hardware
target selector.** This implementation does not make it safe to leave both
UPDI pins connected to a shared UPDI line. Continue manually switching the
UPDI connection to the target being programmed. EEPROM persistence depends on
the device's EEPROM-preserve setting during chip erase; the supplied ATtiny
profile enables EEPROM preservation.

### Single-node UNO reflash and communication test

For a setup with one Uno master and only ATtiny1614 node 1 connected, use
`comprehensive_test_uno_node1.sh` from the repository root. This script
rebuilds and reflashes the strict-source Uno JTAG2UPDI image, then builds and
flashes `attiny1614/BlinkNode1/BlinkNode1.ino` and runs the node 1 command
checks. Do not use the generic Arduino CLI build of the current
`andruino/uno/jtag2updi` source for this master: use the strict-source package
with `flash-sketch --strict-master`.

The task-specific Uno source set is packaged under
`andruino/uno/uno-jtag2updi-strict`; the recovered source snapshots are also
packaged under `andruino/nano/nano-jtag2updi-strict`. The current Uno package
adds bounded `MOVE` forwarding and a 128-byte response buffer. Rebuild it with
the custom Windows builder and check its task-specific hash:

```powershell
$output = Join-Path $env:TEMP "uno-jtag2updi-strict-build"
.\tools\build-uno-firmware.ps1 `
  -SourceDirectory ".\andruino\uno\uno-jtag2updi-strict" `
  -OutputDirectory $output
Get-FileHash (Join-Path $output "jtag2updi-fixed.hex") -Algorithm SHA256
```

The expected SHA-256 is
`da81995aad8792513af0e7d5a3aa28956d7c2c1abb465b91e2f9521ce31f96cd`.
The Termux test builds the same package with
`andruino/uno/uno-jtag2updi-strict/build-strict-master.sh`, checks this hash,
and only then flashes it. This custom build uses Arduino AVR core `1.8.8` and
AVR-GCC `7.3.0-atmel3.6.1-arduino7`; it deliberately does not use Arduino CLI
to build the master. The Nano must use the separate archived baseline HEX with
SHA-256 `19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`.
No prebuilt HEX needs to be copied to the phone for the default single-node
protocol test.

Copy the complete `andruino` directory to the phone so the strict source
package, build helper, and ATtiny library are all present:

```powershell
adb push andruino /sdcard/Download/
adb push comprehensive_test_uno_node1.sh /sdcard/Download/
```

In Termux, install and run the test:

```sh
cp ~/storage/downloads/comprehensive_test_uno_node1.sh ~/
chmod 700 ~/comprehensive_test_uno_node1.sh
andruino-flash devices
UNO_USB=/dev/bus/usb/001/008
~/comprehensive_test_uno_node1.sh "$UNO_USB"
```

Use the current USB path shown by `andruino-flash devices`; it can change after
reconnecting the Uno. If it is the only supported USB adapter, the script can
discover the path automatically. The single-node test leaves node 1 connected
to D5/D6 while it reflashes the Uno and ATtiny. Keep exactly one target
connected. If the node is blank or does not respond, first flash `BlinkNode1`
directly through the single D6-to-UPDI connection, omitting `--node`; then run
the test. The test refuses to proceed if any address other than node 1 is
discovered. Its normal ATtiny flash step uses `--node 1`.
The script ends in COMM mode with the LED off and the node's logical UPDI
selection state disabled. This is not electrical isolation; the tested setup
has a direct D6-to-PA0 connection.

The default test builds and reflashes the MOVE-enabled strict master, then
flashes node 1 and runs all communication checks. If that strict master has
just been reflashed and verified separately, use `--master-already-flashed`.
This still flashes node 1 and runs all communication checks; it is not the
communication-only `--no-flash` mode:

```sh
~/comprehensive_test_uno_node1.sh --master-already-flashed "$UNO_USB"
```

Use `--no-flash` to rerun communication checks without reflashing either
device:

```sh
~/comprehensive_test_uno_node1.sh --no-flash "$UNO_USB"
```

This test exercises protocol responses and the firmware's logical state only.
The current `AndruinoBusNode` implementation does not drive the valve or motor
hardware and returns placeholder encoder/angle values; a passing test does not
verify an AS5600, motor, valve, or their wiring. Keep load power disconnected
unless separately testing properly wired, current-limited hardware.

Older wiring notes describe unverified PMOS gate alternatives and disagree
about the gate pin. They are not part of this test setup. The validated
single-node wiring uses Uno D6 directly to PA0/UPDI, with D5 for the control
bus. `UPDI ENABLE`/`DISABLE` and node selection are protocol/software states,
not electrical isolation. See
[`ATTINY1614_NODE1_WIRING.md`](ATTINY1614_NODE1_WIRING.md) and
[`FRESH_UPDI_CONTROL_BUS.md`](FRESH_UPDI_CONTROL_BUS.md) for their explicit
legacy/unverified labels.

### Current single-node DRV8871/AS5600 nine-point actuator test

The current Node 1 hardware uses a DRV8871 motor driver and a separate valve
MOSFET, not the L298N setup described below. Keep Node 1 as the only connected
slave, with the Nano's D5 bus and D6-to-UPDI wiring as documented in
[`ATTINY1614_NODE1_WIRING.md`](ATTINY1614_NODE1_WIRING.md). The Uno/Nano master is flashed
with the strict-source JTAG2UPDI master whose SHA-256 is
`3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`;
Node 1 must report `ATTINY1614-DRV8871-AS5600-1`.

#### From a clean checkout: build, flash, and test

The commands below assume Windows PowerShell, Termux, the updated Andruino
Flash app, one connected ATtiny1614 node, and the direct UPDI wiring documented
in [`ATTINY1614_NODE1_WIRING.md`](ATTINY1614_NODE1_WIRING.md). If the checkout
already exists, update it with `git pull --ff-only` instead of cloning again.

On the PC, clone the repo, build/install the app, and copy the strict master
source, Node 1 sketch, CLI, and test runners to shared Downloads:

```powershell
git clone https://github.com/djokica1984/flasher.git
Set-Location .\flasher
.\gradlew.bat :app:assembleDebug
adb install -r app\build\outputs\apk\debug\app-debug.apk
adb shell "mkdir -p /sdcard/Download/andruino/uno /sdcard/Download/andruino/attiny1614"
adb push .\releases\uno-jtag2updi\strict-source /sdcard/Download/andruino/uno/
adb push .\andruino\attiny1614\DRV8871AS5600Node1 /sdcard/Download/andruino/attiny1614/
adb push .\tools\andruino-flash /sdcard/Download/
adb push .\nine_point_l298_node1.sh /sdcard/Download/
adb push .\nine_point_drv8871_node1.sh /sdcard/Download/
```

Open Andruino Flash on Android and grant file access and USB permission. In
Termux, prepare storage and the pinned Arduino build environment:

```sh
pkg update
pkg upgrade
pkg install proot-distro git coreutils findutils gawk
termux-setup-storage
mkdir -p ~/bin ~/drv8871-test/bin

proot-distro install ubuntu
proot-distro login ubuntu -- bash -lc \
  'apt update && apt install -y ca-certificates curl'
proot-distro login ubuntu -- bash -lc \
  'curl -fsSL https://raw.githubusercontent.com/arduino/arduino-cli/master/install.sh | BINDIR=/usr/local/bin sh -s 1.2.2'
proot-distro login ubuntu -- bash -lc '
  arduino-cli config init
  arduino-cli config add board_manager.additional_urls https://drazzy.com/package_drazzy.com_index.json
  arduino-cli core update-index
  arduino-cli core install arduino:avr@1.8.8
  arduino-cli core install megaTinyCore:megaavr@2.6.11
'

cp ~/storage/downloads/andruino-flash ~/bin/andruino-flash
cp ~/bin/andruino-flash ~/drv8871-test/bin/andruino-flash
cp ~/storage/downloads/nine_point_l298_node1.sh ~/drv8871-test/
cp ~/storage/downloads/nine_point_drv8871_node1.sh ~/drv8871-test/
chmod 700 ~/bin/andruino-flash ~/drv8871-test/bin/andruino-flash
chmod 700 ~/drv8871-test/nine_point_l298_node1.sh \
  ~/drv8871-test/nine_point_drv8871_node1.sh
```

Set the master platform to `uno` for an Uno or `nano` for a classic Nano. The
same strict-source tree builds the combined JTAG2UPDI flasher and communication
master; `--strict-master` builds that source and checks its expected hash before
flashing. Do not use the ordinary Arduino CLI build or the unrelated
paint-JTAG2UPDI sketch:

```sh
AF="$HOME/bin/andruino-flash"
ROOT=/storage/emulated/0/Download/andruino
STRICT_SOURCE="$ROOT/uno/strict-source"
MASTER_PLATFORM=uno
bash "$AF" devices
MASTER_USB=/dev/bus/usb/001/REPLACE_WITH_CURRENT_PATH
bash "$AF" flash-sketch --strict-master --platform "$MASTER_PLATFORM" \
  --usb-device "$MASTER_USB" "$STRICT_SOURCE/jtag2updi.ino"
```

The current strict master image hash is
`3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`.
Replace `MASTER_PLATFORM=uno` with `nano` if appropriate for the connected
board.

For a **blank** Node 1, keep only that node physically connected to the bus
and wire master D6 directly to its PA0/UPDI pin. Build the matching sketch and
flash the generated HEX without `--node`; the blank node cannot respond to bus
selection, so programming uses the direct-UPDI fallback:

```sh
NODE_SKETCH="$ROOT/attiny1614/DRV8871AS5600Node1/DRV8871AS5600Node1.ino"
bash "$AF" build --platform attiny1614 "$NODE_SKETCH"
NODE_HEX="${NODE_SKETCH}.hex"
test -f "$NODE_HEX"
bash "$AF" flash-platform --usb-device "$MASTER_USB" attiny1614 "$NODE_HEX"
```

Continue only when AVRDUDE reports flash read-back verification (8,179 bytes
for the verified build). Then run the addressed preflight:

```sh
bash "$AF" bus --usb-device "$MASTER_USB" PING 1
bash "$AF" bus --usb-device "$MASTER_USB" VERSION 1
bash "$AF" bus --usb-device "$MASTER_USB" VDD 1
bash "$AF" bus --usb-device "$MASTER_USB" STATUS 1
```

Confirm version `ATTINY1614-DRV8871-AS5600-1`, plausible VDD, motor and valve
OFF, and motion IDLE. The nine-point runner uses addressed Node 1 commands and
does not require `DISCOVER`, `MODE COMM`, or `MODE FLASH`. To persist a selected
node for later bus-assisted flashing, `DISCOVER` must first report only Node 1,
then run `SELECT 1`; global discovery/mode responses have been intermittent,
so stop if either step does not verify its result.

The actuator test is not a dry run: it moves the motor and pulses the valve 17
times. Verify current limits, free travel, valve driver ratings, and a
reachable physical cutoff before starting:

```sh
bash ~/drv8871-test/nine_point_drv8871_node1.sh --no-flash "$MASTER_USB"
```

The runner homes, visits all nine stations in both directions, checks final
absolute home within 8 counts, and exits with outputs OFF. Keep the 24 V supply
in the intended safe state; the script does not power-cycle it.

The staged Termux runner is `~/drv8871-test/nine_point_drv8871_node1.sh`; its
matching CLI is in `~/drv8871-test/bin/`. The runner checks Node 1 directly
with `PING` rather than using the unreliable global `DISCOVER` and `MODE COMM`
commands. This is valid only for the stated single-node wiring. After checking
the current Nano adapter path and completing the physical safety checks in the
wiring guide, run:

```sh
andruino-flash devices
NANO_USB=/dev/bus/usb/001/REPLACE_WITH_NANO_PATH
bash ~/drv8871-test/nine_point_drv8871_node1.sh --no-flash "$NANO_USB"
```

`--no-flash` skips reprogramming the already-verified node; it does not skip
the actuator cycle. The test homes to absolute AS5600 angle 0 in one encoder-
controlled move of up to 2048 counts, visits nine stations, pulses the valve
at each forward and reverse stop, returns through point 0, and verifies final
absolute home within 8 counts. The node samples the
encoder locally every 5 ms during each MOVE; the existing command and
communication protocol is unchanged. Keep both actuator supplies off until
ready to run, verify the motor stall current/current limit and valve MOSFET
ratings, ensure free travel, and keep the supply cutoff reachable. The master
compares MOVE response tokens directly and uses a 128-byte buffer so long
STATUS lines are not discarded. Node 1 confirms encoder direction using
consecutive samples before setting the move target.

The 2026-11-29 run flashed Node 1 through the master's persisted FLASH/selection
state; AVRDUDE verified all 8,179 flash bytes. The separate `--node 1`
mode-switch request may time out on a stale serial response. Verify the
persisted selection with `SELECT 1`; when it reports Node 1 selected in FLASH
mode, `flash-platform` without `--node` uses that state for programming. The
Android bridge's RESTORE reader now waits for an `OK MODE ...` line rather than
accepting the first unrelated response.

After confirming Node 1 reported `ATTINY1614-DRV8871-AS5600-1`, the nine-point
test ran with `--no-flash` and the 24 V supply left on. Preflight VDD was
4,902 mV. It homed within 7 counts, visited all nine stations in both
directions, pulsed the valve 17 times at 100 ms, and reported
`CYCLE_COMPLETE`. The return sweep ended 14 counts from absolute zero, so a
requested 14-count final correction brought the shaft to raw angle 4090
(6-count error). The runner now performs this final absolute-home check and
correction automatically. Final STATUS was motor OFF, valve OFF, motion IDLE.
The response-matching
master hash is
`3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`.

### Legacy single-node L298N/AS5600 nine-point actuator test

This is the physical motor/valve test. It requires the task-specific MOVE-
enabled Uno master (`da81995...`) and node firmware
`ATTINY1614-L298N-AS5600-5`; the archived baseline master
(`19889521...`) cannot forward the bounded `MOVE` commands. Keep only Node 1
on the D5 bus and only its UPDI pin connected to Uno D6. The L298N uses the
shared motor supply for both loads; follow the wiring, current, and cutoff
checks in [`ATTINY1614_L298N_NODE1.md`](ATTINY1614_L298N_NODE1.md).

From the PC checkout, deploy the complete sketch/source tree, CLI, and test
drivers to shared Downloads:

```powershell
adb push andruino /sdcard/Download/
adb push tools/andruino-flash /sdcard/Download/andruino-flash
adb push nine_point_l298_node1.sh /sdcard/Download/
adb push comprehensive_test_l298_node1.sh /sdcard/Download/
```

In Termux, install/update the CLI and test drivers. The `~/bin` directory must
already be on `PATH` as described in section 4:

```sh
cp ~/storage/downloads/andruino-flash ~/bin/andruino-flash
chmod 700 ~/bin/andruino-flash
cp ~/storage/downloads/nine_point_l298_node1.sh ~/
cp ~/storage/downloads/comprehensive_test_l298_node1.sh ~/
chmod 700 ~/nine_point_l298_node1.sh ~/comprehensive_test_l298_node1.sh
ROOT=/storage/emulated/0/Download/andruino
andruino-flash devices
UNO_USB=/dev/bus/usb/001/003  # replace with the current Uno adapter path
```

Build, hash-check, and flash the MOVE-enabled strict Uno master. This is a
different image from the archived baseline/Nano HEX:

```sh
MASTER_HEX=/storage/emulated/0/Download/uno-jtag2updi-l298n.hex
proot-distro login ubuntu -- bash \
  "$ROOT/uno/uno-jtag2updi-strict/build-strict-master.sh" \
  "$ROOT/uno/uno-jtag2updi-strict" "$MASTER_HEX"
echo "da81995aad8792513af0e7d5a3aa28956d7c2c1abb465b91e2f9521ce31f96cd  $MASTER_HEX" | sha256sum -c -
andruino-flash flash-platform --usb-device "$UNO_USB" uno "$MASTER_HEX"
```

For a blank or non-responding Node 1, provision its firmware directly over the
single D6-to-UPDI connection before running the bus-based test. Omit `--node`
here because a blank target cannot answer bus selection commands:

```sh
andruino-flash flash-sketch --platform attiny1614 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/L298NNode1/L298NNode1.ino"
```

For an already responding Node 1, the default nine-point command discovers
Node 1, reflashes the L298N sketch through the bus, verifies flash read-back,
homes to absolute AS5600 angle 0 (within 8 counts), visits all nine stations,
and pulses the valve at the forward and reverse stops:

```sh
~/nine_point_l298_node1.sh "$UNO_USB"
```

Use `--no-flash` only when node version 5 is already installed. It skips the
node reflash but still runs the complete actuating cycle:

```sh
~/nine_point_l298_node1.sh --no-flash "$UNO_USB"
```

The script has no operator prompts by design, so complete every physical
preflight check in the wiring guide before starting it; the bus checks do not
verify pulldowns, supply ratings, current limits, free travel, or cutoff
accessibility. Do not leave the test unattended. A successful run ends with
`CYCLE_COMPLETE: ... 17 valve pulses; outputs OFF`; any interrupted run is not
a completed cycle. The optional `comprehensive_test_l298_node1.sh` is a
separate prompted motor/valve/encoder diagnostic, not a substitute for the
nine-point cycle. Do not run `comprehensive_test_uno_node1.sh` afterward unless
you intend to replace the L298N firmware with `BlinkNode1`.

### Full seven-node communication and reflash test

With the address-specific `BlinkNode1` through `BlinkNode7` sketches present
under `$ROOT/attiny1614`, install the updated CLI and copy
`comprehensive_test.sh` to Termux as `~/comprehensive_test_nano.sh`. Then run:

```sh
chmod 700 ~/comprehensive_test_nano.sh
andruino-flash devices
NANO_USB=/dev/bus/usb/001/012
andruino-flash bus --usb-device "$NANO_USB" MODE COMM
andruino-flash bus --usb-device "$NANO_USB" DISCOVER
~/comprehensive_test_nano.sh "$NANO_USB"
```

Replace the example USB path with the current path from `andruino-flash devices`.
Do not continue unless `DISCOVER` reports
`OK NODES 1,2,3,4,5,6,7`. The test expects the Nano's D5 communication bus and
D6 UPDI/flashing connection to be wired to the node system, with shared
ground. If discovery reports no nodes, check those connections, node power,
and set `MODE COMM` before retrying.

The script discovers all seven nodes, verifies initial PING,
rebuilds and reflashes each address-specific sketch with AVRDUDE read-back
verification, then tests status/version, LED/blink, UPDI gating, virtual
valve/motor commands, stop, motion status, and encoder responses. It restores
COMM mode and turns the LEDs off afterward. Keep actuator loads disconnected:
the script sends motor and valve commands, while the generic `BlinkNodeN`
firmware only verifies logical command responses and does not validate
physical motors, valves, or sensors. The test runs once; it flashes each node
once. Use `--no-flash` for later communication-only reruns.

The 2026-11-28 Nano USB-C run completed all 175 checks with zero failures and
read-back verified 6,140 flash bytes for each node. A `BUS_RESTORE_WARN` was
logged during the Node 7 flash because a restore response exceeded the app's
size limit; the subsequent `MODE COMM` succeeded and the remaining tests
passed. See the [verified baseline](VERIFIED_BASELINE.md) for the full result.

To rerun only communications and command checks after a failed test, without
reflashing the nodes, pass `--no-flash` before the USB path:

```sh
~/comprehensive_test_nano.sh --no-flash "$NANO_USB"
```

The checked-in [verified baseline](VERIFIED_BASELINE.md) records the exact
source and release hashes, tool versions, and the latest tested results for
both master boards.

## 9. Verify and troubleshoot

A successful compile prints `Built ...` and the HEX path. A successful flash
ends with `RESULT success` and AVRDUDE output such as:

```text
688 bytes of flash verified
```

The phone-side operation log is written under
`/storage/emulated/0/Download/AndruinoFlash/` by default. Change its location
with `ANDRUINO_RESULT_DIR`.

Common problems:

- **No supported serial adapter:** check USB OTG/host mode, cable/hub power,
  USB connection, and the Android permission; then run `andruino-flash devices`.
- **Multiple adapters error:** pass `--usb-device` with the current path from
  `devices`. Never assume that a previous `/dev/bus/usb/...` path still refers
  to the same adapter after reconnecting.
- **`programmer is not responding`:** verify adapter selection, target
  platform, Nano bootloader baud, and whether the selected board is currently
  running its bootloader or JTAG2UPDI firmware as required. The default
  `-c arduino` upload requires a responsive serial bootloader; `resp=0x00`
  means the bootloader handshake did not succeed. ArduinoISP-over-SPI is a
  separate path and requires a board already running ArduinoISP plus the
  correct RESET/MOSI/MISO/SCK wiring.
- **ATtiny sign-on or UPDI error:** confirm common ground, target power,
  compatible logic levels, UPDI wiring, and JTAG2UPDI firmware on the selected
  programmer. Try `andruino-flash signature --usb-device "$UNO_USB"` (or
  `$NANO_USB`) before writing flash.
- **Compiled and verified, but device behavior is wrong:** verification only
  proves flash contents match the HEX. Check sketch pin selection, wiring,
  clock/fuse configuration, and LED polarity separately.
- **`tail: cannot open ...log` appears briefly:** the Termux CLI starts
  listening just before Android creates the log. If AVRDUDE output follows and
  the command ends in `RESULT success`, this is a startup timing message.
- **AVRDUDE config-version warning:** if the write and verify complete and
  `RESULT success` is reported, this warning did not prevent that operation.

## Reference versions and build results

The tested environment used:

| Component | Version/profile |
|---|---|
| Android | Android 16, ARM64 phone |
| AVRDUDE | Bundled AVRDUDE 8.3 build |
| Arduino CLI | 1.2.2 |
| Arduino AVR Boards | 1.8.8 |
| megaTinyCore | 2.6.11 |
| Uno | `arduino:avr:uno`, 115200 baud |
| Nano | `arduino:avr:nano:cpu=atmega328old`, 57600 baud |
| ATtiny1614 | `megaTinyCore:megaavr:atxy4`, 16 MHz internal |

Reference Blink builds were about 922-924 bytes for Uno/Nano and 686-688 bytes
for ATtiny1614, with 9-10 bytes of global variables. JTAG2UPDI builds were
3,984 bytes with 715 bytes of global variables in an earlier, pre-control-bus
build. A separate control-bus Nano-profile rebuild was 13,106 bytes with 1,676
bytes of global memory, but it did not communicate with the nodes. The
15,216-byte Uno-tested master HEX did pass the full Nano test when uploaded at
the Nano old-bootloader rate. See the verified baseline for exact hashes and
the complete test record.
