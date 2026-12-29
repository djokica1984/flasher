# Andruino Flash

Andruino Flash is an Android USB-host app that runs bundled AVRDUDE 8.3 and
exposes its command-line options through a Termux command. The USB serial
connection is opened by Android; AVRDUDE inherits the authorized USB file
descriptor and performs serial bulk transfers directly. No Termux AVRDUDE,
PTY, socket, or Java serial-data proxy is used.

The app supports USB-serial adapters recognized by
`usb-serial-for-android` and serial programmers configured in the bundled
AVRDUDE configuration. This includes common CH340/CH341, FTDI, CP210x, PL2303,
and CDC-ACM adapters. AVRDUDE programmers that require their own USB protocol
(for example, USBasp or Atmel ICE) are not supported by the current USB-serial
file-descriptor backend. A programmer/target combination must also be
electrically and protocol-compatible with the board.

For the complete from-scratch guide—including Android installation, Termux
and Arduino CLI setup, USB selection, and Uno/Nano/ATtiny1614 flashing steps—
see [docs/REPRODUCING.md](docs/REPRODUCING.md). The exact tested toolchain,
firmware fingerprints, and current Uno/Nano test outcomes are recorded in
[docs/VERIFIED_BASELINE.md](docs/VERIFIED_BASELINE.md).

For a Windows-only uploader that flashes compiled AVR HEX files through
ArduinoISP, see
[docs/WINDOWS_ARDUINOISP_UPLOADER.md](docs/WINDOWS_ARDUINOISP_UPLOADER.md).

For the single-ATtiny1614 V1350/FT232 Optiboot workflow—including UPDI
bootloader provisioning, UART application uploads, and UPDI recovery—see
[docs/ATTINY1614_WINDOWS_OPTIBOOT_REPRODUCTION.md](docs/ATTINY1614_WINDOWS_OPTIBOOT_REPRODUCTION.md).
The Windows helper is `tools/attiny1614_windows.ps1`.

For the experimental direct-FT232 two-node addressed-UART POC, see
[docs/ATTINY1614_TWO_NODE_UART_POC.md](docs/ATTINY1614_TWO_NODE_UART_POC.md).
The standard-Optiboot preselection utility is
`tools/attiny1614-addressed-optiboot.py`; it uses 2400 baud for addressed
application commands and 115200 baud for AVRDUDE after the selected node resets.
The Node 1/2 addressed Blink applications can be rebuilt with
`tools/build-attiny1614-addressed-optiboot.ps1`.

For the Digispark-style ATtiny85 bootloader and USB blink procedure, including
reusable Windows PowerShell scripts, see
[docs/ATTINY85_DIGISPARK_FLASHING.md](docs/ATTINY85_DIGISPARK_FLASHING.md).

## Build

Requirements: Android Studio/SDK, JDK 17, Android NDK `28.2.13676358`, CMake
`3.22.1`, and Gradle 8.13 or a compatible wrapper installation. Build the ARM64
debug APK with:

```powershell
.\gradlew.bat assembleDebug
```

The APK is written to `app/build/outputs/apk/debug/app-debug.apk`.
AVRDUDE's Android USB-serial backend is in
`avrdude-upstream/src/ser_posix.c`; the GPL license is in
`avrdude-upstream/COPYING`. Gradle packages the prebuilt executable from
`app/src/main/jniLibs/arm64-v8a/libavrdude.so`.

## First use and CLI

Install the debug APK with ADB:

```powershell
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

Launch **Andruino Flash**. Grant All files access if firmware is stored in
shared storage, then authorize the USB-serial device. Android may
require authorization again after reinstalling the renamed app or when a
different USB device is connected.

Copy `tools/andruino-flash` to Termux's `~/bin/`, make it executable, and ensure
that directory is on `PATH`. If you first copied the script to shared Downloads:

```sh
cp /storage/emulated/0/Download/andruino-flash ~/bin/andruino-flash
chmod +x ~/bin/andruino-flash
```

The convenience commands retain the original JTAG2UPDI/ATtiny1614 defaults:

```sh
andruino-flash signature
andruino-flash flash /storage/emulated/0/Download/firmware.hex
```

### Build and flash Arduino sketches from Termux

`andruino-flash build` uses the Arduino CLI installed in the Termux Ubuntu
proot (`proot-distro login ubuntu -- arduino-cli`). By default it builds every
`.ino` under `/storage/emulated/0/Download/andruino`, choosing the target from
its parent platform folder:

| Folder | Build target |
|---|---|
| `uno` | Arduino Uno (`arduino:avr:uno`) |
| `nano` | Arduino Nano, ATmega328P old bootloader (`arduino:avr:nano:cpu=atmega328old`) |
| `attiny1614` | ATtiny1614, megaTinyCore (`megaTinyCore:megaavr:atxy4`) |

Each successful build places `<sketch-name>.ino.hex` beside the `.ino` file.
Build all sketches, or specify one sketch directory or `.ino` file. For a
sketch outside a recognized platform folder, pass `--platform` explicitly;
the sketch contents do not identify a unique board target.

```sh
andruino-flash build
andruino-flash build /storage/emulated/0/Download/andruino/uno/Blink1000
andruino-flash build --platform uno /storage/emulated/0/Projects/Blink/Blink.ino
```

`flash-sketch` builds the selected sketch and then flashes its generated HEX
using the selected target/programmer profile. The platform is inferred from
the sketch's parent folder when possible, or can be specified with
`--platform`. For the recovered strict master, use its hash-checked
`--strict-master` build mode rather than the generic Arduino CLI build.
`flash-platform` flashes an already-built HEX:

```sh
# List serial adapters. Paths shown here identify USB adapters, not boards.
andruino-flash devices

# Set these to the current values from `devices` and your chosen sketch tree.
UNO_USB=/dev/bus/usb/001/008
NANO_USB=/dev/bus/usb/001/009
ROOT=/storage/emulated/0/Download/andruino
MASTER_HEX=/storage/emulated/0/Download/uno-jtag2updi-strict.hex
# Copy releases/uno-jtag2updi/uno-jtag2updi-strict.hex to MASTER_HEX first.
echo "19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d  $MASTER_HEX" | sha256sum -c -

# Uno itself.
andruino-flash flash-sketch --platform uno --usb-device "$UNO_USB" \
  "$ROOT/uno/Blink1000/Blink1000.ino"

# Nano itself.
andruino-flash flash-sketch --platform nano --usb-device "$NANO_USB" \
  "$ROOT/nano/Blink1000/Blink1000.ino"

# Build the current VDD/MOVE strict source on Windows with
# tools/build-uno-firmware.ps1, transfer that generated HEX here, then flash it.
MASTER_HEX=/storage/emulated/0/Download/uno-jtag2updi-strict-source-build.hex
echo "3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86  $MASTER_HEX" | sha256sum -c -
# Uno master and its ATtiny.
andruino-flash flash-platform --usb-device "$UNO_USB" uno "$MASTER_HEX"
andruino-flash flash-sketch --platform attiny1614 --node 1 --usb-device "$UNO_USB" \
  "$ROOT/attiny1614/BlinkNode1/BlinkNode1.ino"

# Nano master: use the same generated HEX with the old-bootloader upload profile.
andruino-flash flash-platform --usb-device "$NANO_USB" nano "$MASTER_HEX"
andruino-flash flash-sketch --platform attiny1614 --usb-device "$NANO_USB" \
  "$ROOT/attiny1614/Blink1000/Blink1000.ino"

# Equivalent commands for HEX files already built in those directories.
andruino-flash flash-platform --usb-device "$UNO_USB" uno \
  "$ROOT/uno/Blink1000/Blink1000.ino.hex"
andruino-flash flash-platform --usb-device "$NANO_USB" nano \
  "$ROOT/nano/Blink1000/Blink1000.ino.hex"
andruino-flash flash-platform --usb-device "$UNO_USB" uno "$MASTER_HEX"
andruino-flash flash-platform --usb-device "$UNO_USB" attiny1614 \
  "$ROOT/attiny1614/Blink1000/Blink1000.ino.hex"
andruino-flash flash-platform --usb-device "$NANO_USB" nano "$MASTER_HEX"
andruino-flash flash-platform --usb-device "$NANO_USB" attiny1614 \
  "$ROOT/attiny1614/Blink1000/Blink1000.ino.hex"
```

For a Nano running ArduinoISP to program an Uno, use `--programmer arduinoisp`.
Here `--platform uno` is the target, while `--usb-device "$NANO_USB"` selects
the Nano programmer. This direct Android USB-serial path speaks STK500v1
without running AVRDUDE; the default remains AVRDUDE. It currently supports
Uno/Nano ATmega328P targets and requires `--yes` because it chip-erases flash:

```sh
andruino-flash signature --programmer arduinoisp --usb-device "$NANO_USB"
andruino-flash flash-sketch --platform uno --programmer arduinoisp --yes \
  --usb-device "$NANO_USB" "$ROOT/uno/Blink1000/Blink1000.ino"
andruino-flash flash-platform --programmer arduinoisp --yes \
  --usb-device "$NANO_USB" uno "$ROOT/uno/Blink1000/Blink1000.ino.hex"
# Fixed 100 ms on / 100 ms off verification sketch.
andruino-flash flash-sketch --platform uno --programmer arduinoisp --yes \
  --usb-device "$NANO_USB" "$ROOT/uno/Blink100ms/Blink100ms.ino"
```

Chip erase clears the target bootloader; EEPROM may also be erased depending
on its EESAVE fuse. See
[docs/REPRODUCING.md](docs/REPRODUCING.md#nano-as-isp-programmer) for details.

The reciprocal setup—an Uno running ArduinoISP programming the Nano's strict
JTAG2UPDI master over SPI—was verified on 2026-11-28, followed by the complete
seven-node Nano test. For a from-source reflash, rebuild
`releases/uno-jtag2updi/strict-source` with
`tools/build-uno-firmware.ps1 -UseSketchEntry`, then upload that generated HEX;
the checked-in release HEX is a hash reference, not the source compilation
step. This compiles the reconstructed `.ino` wrapper around the original
`jtag2updi.cpp`; it reproduces the verified image hash. The Nano's bootloader
was later restored and the freshly rebuilt master was verified over USB
serial. See
[the Uno-to-Nano recovery and test procedure](docs/REPRODUCING.md#using-an-uno-running-arduinoisp-to-program-the-nano-master)
and the [verified baseline](docs/VERIFIED_BASELINE.md).

### Nano serial LED test

The Nano-specific `NanoMasterBlink` sketch blinks the built-in LED at 1 Hz by
default and accepts `BLINK <Hz>` (0.1–20.0 Hz), `ON`, `OFF`, `STATUS?`, and
`HELP` over USB serial. Flash it directly through the Nano bootloader, then
send commands through the Andruino USB-serial CLI:

```sh
NANO_USB=/dev/bus/usb/001/002
andruino-flash flash-sketch --platform nano --usb-device "$NANO_USB" \
  "$ROOT/nano/NanoMasterBlink/NanoMasterBlink.ino"
andruino-flash serial --usb-device "$NANO_USB" --baud 115200 "BLINK 2"
andruino-flash serial --usb-device "$NANO_USB" --baud 115200 "STATUS?"
```

This preserves the Nano bootloader but replaces its ArduinoISP sketch.
Reflash ArduinoISP before using the Nano as an SPI programmer again. See
[docs/NANO_SERIAL_BLINK.md](docs/NANO_SERIAL_BLINK.md).

### Uno/Nano control bus

The verified strict-source JTAG2UPDI master firmware supports up to seven
addressed ATtiny1614 nodes on the same D5 half-duplex bus. For the archived
baseline used by the seven-node test, rebuild
`releases/uno-jtag2updi/strict-source` with
`tools/build-uno-firmware.ps1 -UseSketchEntry` and upload that generated HEX to
either board (using Nano's old-bootloader profile for the Nano). The separate
`andruino/uno/uno-jtag2updi-strict` package is a task-specific Uno image for the
L298N test. Do not use `flash-sketch` on
`andruino/uno/jtag2updi/jtag2updi.ino` for this system: that CLI build is not
the verified strict master image. Use `-UseSketchEntry` with the custom
builder for the reconstructed strict-source `.ino` wrapper. On Android,
`flash-sketch --strict-master` compiles that source, checks its hash, and
flashes the resulting HEX; see
[the reproduction steps](docs/REPRODUCING.md#compile-and-flash-the-strict-ino-through-andruino-flash).
A single-node Uno test is documented in
[docs/REPRODUCING.md](docs/REPRODUCING.md); exact outcomes are in
[docs/VERIFIED_BASELINE.md](docs/VERIFIED_BASELINE.md).
A separate Nano-profile rebuild was flash-verified but did not communicate;
the known-good HEX and results are in the
[verified baseline](docs/VERIFIED_BASELINE.md). The Android app uses the USB
path and AVRDUDE arguments supplied by the CLI and does not need to know which
master board is connected.
The recorded seven-node comprehensive test used the archived baseline image.
The prior VDD/MOVE strict master and updated Node 1 were hardware-tested together
in a single-node setup. The response-matching master and Node 1 firmware were
flashed and read-back verified, and the updated Android bridge is installed.
Addressed `PING`, `VERSION`, VDD, `STATUS`, and `ANGLE` queries work; global
discovery and mode-switch response handling remain unreliable. The single-node
runner uses addressed preflight checks and assumes only Node 1 is connected.
The strict master compares MOVE acknowledgement tokens directly and has a
128-byte node-response buffer; Node 1 confirms encoder direction across
consecutive samples. On 2026-11-29, the nine-point cycle completed with the
24 V supply kept on: all nine stations were visited in both directions, the
valve pulsed 17 times, and the shaft was corrected to within 6 counts of
absolute zero. Final status was motor OFF, valve OFF, and motion IDLE. This
does not replace a full seven-node rerun.
See the [VDD telemetry hardware check](docs/REPRODUCING.md#vdd-telemetry-hardware-check).

```sh
andruino-flash bus --usb-device "$UNO_USB" PING 1
andruino-flash bus --usb-device "$UNO_USB" STATUS 2
andruino-flash bus --usb-device "$UNO_USB" BLINK 2 200
andruino-flash bus --usb-device "$UNO_USB" PING 3
andruino-flash bus --usb-device "$UNO_USB" SELECT 1
andruino-flash bus --usb-device "$UNO_USB" MODE COMM
andruino-flash voltages --usb-device "$UNO_USB"
```

The `voltages` command reports estimated millivolts for the master and every
discovered slave. It requires the VDD-enabled strict master and updated
ATtiny1614 node sketches; the readings use nominal internal references and are
not a substitute for a calibrated meter.

`MODE FLASH` and `MODE COMM` set the system-wide state on the master and every
configured node. `SELECT 1` through `SELECT 7` sends the target ID to every configured node; each node records
whether it is selected without changing its mode. These
software states do **not** electrically isolate either UPDI pin or select the
physical UPDI connection. Continue manually switching UPDI to the target being
programmed. Enter system-wide `MODE FLASH`, use `SELECT 1` through `SELECT 7` to record the intended target at every node, and use `MODE COMM` to
leave flashing mode. In FLASH mode the selected node's LED is solid ON and
the other nodes' LEDs are OFF; in COMM mode each node retains its configured
blink behavior.
For LEDs wired from VDD through a resistor to PA5, the output is active-low:
PA5 LOW lights the LED and PA5 HIGH turns it off.
On the standard 14-pin ATtiny1614 package, the bus uses PB3/PB2 (physical
pins 6/7), and the active-low LED output uses PA5 (physical pin 3). PB0
(physical pin 9) is the inverted electrical level of PA5 only in FLASH mode:
PB0 is HIGH while PA5 is LOW (LED lit), and PB0 is LOW while PA5 is HIGH (LED off).
Use PB0 only as a logic signal for a
high-impedance input, not directly on the UPDI bus.
Mode and selection state persist across resets in EEPROM. See the
[control-bus wiring and complete command reference](docs/REPRODUCING.md#8-uno-nano-control-bus-for-seven-attiny1614-nodes).

The Uno profile uses the Arduino bootloader at 115200 baud. The Nano profile
uses the old bootloader at 57600 baud. The ATtiny1614 profile uses JTAG2UPDI at
115200 baud. `--platform` selects the compile target and AVRDUDE protocol;
`--usb-device` selects the physical USB serial adapter the app opens. Thus an
ATtiny wired to the Nano uses platform `attiny1614` and the Nano's USB path,
not platform `nano`. The matching JTAG2UPDI sketch must already be on the
selected board. A USB path is not a permanent board identity; check
`andruino-flash devices` after reconnecting.

Sketch and HEX paths are command arguments and can be changed independently of
the target. Set `ROOT` in the examples to use a different sketch tree. For
build-all, set `ANDRUINO_SKETCH_ROOT` to change the default sketch tree.
`ANDRUINO_RESULT_DIR` changes where CLI logs are written.

The ATtiny build matches the supplied Arduino IDE profile: chip 1614, 16 MHz
internal clock, BOD 1.8 V and disabled, EEPROM retained, millis enabled,
8 ms startup, Wire master/slave, default printf/PWM, all-pin attach interrupts,
and disabled WDT timeout/window. The non-Optiboot `atxy4` profile reserves the
full 16 KB flash for the sketch, matching the PC build log. Arduino IDE's
upload log also writes the ATtiny fuses; compiling a HEX does not embed fuse
settings in it. The CLI flash command writes only flash. The connected ATtiny's
fuses were read and already match the IDE upload values, so no fuse changes
were needed.

The Arduino CLI runs in Termux's Ubuntu proot; it is not bundled into the
Android APK. AVRDUDE flashing still runs through the Android app and its direct
USB file-descriptor connection.

For other AVRDUDE targets and options, `run` passes arguments through to the
bundled AVRDUDE:

```sh
andruino-flash run -- -c arduino -b 115200 -p m328p \
  -U flash:w:/storage/emulated/0/Download/uno.hex:i -v
```

That example is for an Arduino Uno with a compatible USB-serial connection and
bootloader. A classic Nano with an older bootloader often needs `-b 57600`
instead. Use the `-c` programmer ID and `-p` part ID from the bundled
`avrdude.conf`; all other AVRDUDE command-line options, including memory
operations (`-U`), erase (`-e`), disabling verification (`-V`), verbosity, and fuse
operations, can be supplied after `run --`.

Android owns the USB port, so the app always sets AVRDUDE's port to `COM` and
rejects attempts to select a different `-P` port. The app applies the supplied
`-b` baud rate to the Android USB-serial driver before launching AVRDUDE. If
omitted, it defaults to 115200. The application ID is now
`com.example.andruinoflash`; the earlier ATtiny-only app, if installed, is a
separate Android package.
If multiple supported USB-serial adapters are connected, the app uses the first
one reported by Android; connect only the intended programmer.

The app writes output and result status to
`Download/AndruinoFlash/<request-id>.log`, which the Termux script streams to
the terminal. USB access is granted to the Android app, not to Termux or SSH.
Flashing overwrites the selected AVR memory; use a known-good firmware image.
