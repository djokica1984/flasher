# Copilot instructions

## Repository purpose

Andruino Flash is an ARM64 Android USB-host application plus a Termux CLI for compiling and flashing AVR firmware. The Android app owns USB permissions and serial connections; the Termux command builds sketches or forwards AVRDUDE, bus, serial, and ArduinoISP operations to the app.

## Build and validation commands

The Android build is driven by Gradle from Windows/PowerShell:

```powershell
.\gradlew.bat :app:assembleDebug
.\gradlew.bat :app:lint
```

The APK is `app/build/outputs/apk/debug/app-debug.apk`. The project requires JDK 17, Android SDK platform 35, NDK `28.2.13676358`, CMake `3.22.1`, and Gradle 8.13-compatible tooling. There is no conventional JVM/unit-test suite or Gradle `test` task configuration; validation is mainly hardware-focused.

Install a built APK with:

```powershell
adb install -r app\build\outputs\apk\debug\app-debug.apk
```

The Termux CLI is `tools/andruino-flash`. Copy it to `~/bin/andruino-flash` before using the commands below. Arduino CLI builds run in the Ubuntu proot, not in the Android APK:

```sh
andruino-flash build
andruino-flash build /storage/emulated/0/Download/andruino/uno/Blink100ms
andruino-flash devices
andruino-flash signature --usb-device /dev/bus/usb/001/008
```

Use the environment variables `ANDRUINO_SKETCH_ROOT` and `ANDRUINO_RESULT_DIR` to override the sketch tree and CLI result-log directory. Always run `andruino-flash devices` after reconnecting hardware because USB paths are ephemeral.

Hardware tests are Termux Bash scripts and should only be run with the associated board, wiring, and power supply. The USB path is optional when exactly one adapter is detected:

```sh
./comprehensive_test.sh [--no-flash] [MASTER_USB_PATH]
./comprehensive_test_uno_node1.sh [--no-flash | --master-already-flashed] [UNO_USB_PATH]
./comprehensive_test_l298_node1.sh [--no-flash] [UNO_USB_PATH]
./comprehensive_test_as5600_node1.sh [--no-flash] [UNO_USB_PATH]
./read_as5600_node1.sh [--no-flash] [UNO_USB_PATH]
./nine_point_l298_node1.sh [--no-flash] [MASTER_USB_PATH]
```

`--no-flash` skips firmware reflashing in scripts that support it. The Uno/ATtiny single-node and motor scripts may build or flash firmware and actuate real hardware; inspect `docs/VERIFIED_BASELINE.md` and the relevant `docs/*.md` before running them.

PowerShell helpers under `tools/` build or upload specific Windows-hosted Arduino sketches. They are not part of the Gradle build.

## Architecture

- `app/src/main/java/com/example/andruinoflash/MainActivity.kt` provides USB authorization and all-files-access entry points.
- `FlashService.kt` is the central Android operation dispatcher. It handles `devices`, `run` (AVRDUDE), `bus`, `serial`, and `isp` actions; USB selection, permission, and serial sessions are implemented here.
- `UsbAvrdudeNative.java` exposes `usbexec.c` as JNI. `usbexec.c` forks and executes the bundled AVRDUDE, inheriting the Android USB file descriptor and passing endpoints and CH340 state through `ANDRUINO_USB_*` environment variables. `avrdude-upstream/src/ser_posix.c` consumes those variables and opens the Android-owned descriptor instead of a normal host serial port.
- `ArduinoIspUploader.kt` implements the direct STK500/ArduinoISP path. It parses Intel HEX images, checks target signatures, erases, programs, and read-verifies flash. This path is separate from bundled AVRDUDE.
- `app/src/main/assets/avrdude.conf` is packaged AVRDUDE configuration. The ARM64 prebuilt executable is `app/src/main/jniLibs/arm64-v8a/libavrdude.so`; `app/src/main/cpp/CMakeLists.txt` builds only the small `usbexec` JNI shared library.
- `tools/andruino-flash` builds sketches and translates CLI commands into Android foreground-service intents. It reports operation status through `Download/AndruinoFlash/<request-id>.log`.
- `andruino/` contains Uno, Nano, ATtiny1614, ESP, and Digispark Arduino sketches. `andruino/attiny1614/libraries/AndruinoBusNode/` is the shared ATtiny node library.
- `releases/` contains archived master images and strict-source snapshots. `avrdude-upstream/` is the AVRDUDE source tree used for the bundled implementation and Android USB changes.

The USB device path and AVR target/platform are independent. `--usb-device` selects the physical adapter; `--platform` selects Uno/Nano/ATtiny1614 compile and programmer behavior. For example, an ATtiny1614 attached to a Nano is flashed with platform `attiny1614` and the Nano adapter's USB path.

## Platform and firmware conventions

- Uno target: `arduino:avr:uno`, AVRDUDE programmer `arduino`, 115200 baud, AVR part `m328p`.
- Nano target: `arduino:avr:nano:cpu=atmega328old`, AVRDUDE programmer `arduino`, 57600 baud, AVR part `m328p`.
- ATtiny1614 target: `megaTinyCore:megaavr:atxy4`, JTAG2UPDI programmer, 115200 baud. Compile options mirror the megaTinyCore profile in `tools/andruino-flash`.
- ArduinoISP mode uses STK500v1 directly in Android and requires `--yes` for chip erase. It currently has Uno/Nano ATmega328P-specific geometry.
- The app always supplies AVRDUDE port `COM` and rejects a caller-supplied `-P`. The supplied `-b` value is applied to the Android serial driver; without `-b`, the app defaults to 115200.
- `andruino-flash run -- ...` forwards remaining AVRDUDE arguments. All AVRDUDE memory, fuse, erase, and verification options remain user supplied.

The control-bus master firmware and node firmware are sensitive to exact source provenance. The known-good strict master source is `releases/uno-jtag2updi/strict-source/`; archive the exact generated image and SHA-256 before changing or replacing it. `andruino/uno/jtag2updi/` and `andruino/nano/jtag2updi/` are not substitutes for the verified strict master. Use `flash-sketch --strict-master` with the reconstructed `jtag2updi.ino` entry point and the repository's hash-checked builder.

Address-specific node sketches are `andruino/attiny1614/BlinkNode1/` through `BlinkNode7/`; each corresponds to node address 1 through 7 and uses `AndruinoBusNode`. UPDI selection is software state in the bus protocol but does not electrically isolate the physical UPDI connection.

## Active Nano switch bench handoff

For the user's current D2/A2 and D3/A3 test data, the changed 1 kOhm wiring,
and their preferred collaboration approach, read
[`docs/NANO_SWITCH_BENCH_HANDOFF.md`](../docs/NANO_SWITCH_BENCH_HANDOFF.md)
before making assumptions about the breadboard. Follow the user's requested
scope closely; don't infer current wiring from old notes or ask for generic
disconnect/reconnect steps.

## Key implementation conventions

- Android USB operations run on the `FlashService` single-thread worker and report `START`, informational lines, `RESULT success`, or `ERROR ...` to the request log. Preserve this protocol when extending CLI actions.
- Validate USB device paths against `UsbSerialProber` drivers. Supported adapter selection is implementation-specific: unsupported USB programmers such as USBasp/Atmel ICE do not use this Android serial backend.
- Keep AVRDUDE argument handling allowlisted or explicitly guarded. The Android service owns `-P`/USB selection and must not let Termux open or override the serial connection.
- Preserve result-log streaming behavior: Termux waits for the matching request ID and considers `RESULT success` or `ERROR` the terminal state.
- Keep Intel HEX parsing strict and bounded. Flash writes must verify signatures and read-back data; chip erase is a destructive confirmation boundary.
- Read `docs/VERIFIED_BASELINE.md` before changing master firmware, firmware hashes, or node protocol behavior. It distinguishes exact verified images from experimental or failed builds.
