# Experimental external-HV UPDI firmware

This is a separate, unverified ATmega328P firmware variant based on the
strict-source master. It does not change the verified source or archived HEX.
It retains the existing control-bus code, but is intended for bench recovery
work only until its external switch circuit is designed and checked.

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

## Firmware control signals

The recovery profile assumes an ATmega328P Nano/Uno and uses three logic
outputs:

| Nano pin | MCU pin | Default meaning | Asserted level |
|---|---|---|---|
| D8 | PB0 | Enable the external 12 V-to-PA0 path | High |
| D9 | PB1 | Connect Nano D6 to target PA0 | High |
| D10 | PB2 | Enable target VDD | High |

The experimental diagnostic profile also uses D2 for the 5 V UPDI test switch
and D3 for the 12 V switch test, with active-low firmware logic. This is only a
logic convention; it does not provide a safe electrical gate drive. A PMOS
high-side switch on a 12 V rail needs a gate driver referenced to its source,
with suitable off-state biasing and VGS protection. A Nano's 0-5 V GPIO cannot
directly drive that gate both on and off. The experimental HV selection
command remains locked. Do not connect the 12 V path to D6 or PA0.

The HV selection command is locked out in this build. It must remain disabled
until the 12 V gate driver and divider are corrected and independently checked.

The sequence runs only on `SET_DEVICE_DESCRIPTOR`: it isolates D6, cycles
target VDD off for 115 ms, restores VDD, asserts the HV control for 1 ms,
waits 49 ms, reconnects D6, then sends the UPDI enable key and sync. `GO` and
`SIGN_OFF` turn off HV and isolate D6; target VDD is left on.

The pins and active-high defaults are compile-time settings in `sys.h` and may
need adjustment for the final switch driver. The custom firmware `main()`
bypasses Arduino core initialization, so `ControlBus::init()` explicitly
enables the ADC before using `analogRead()`. The firmware compiled successfully
in Android's Ubuntu proot but has not been tested on hardware. Its build
SHA-256 is
`04399a9e96b05e243baec975f73644705e7c1dfcc8d2ef38b65e4f830753666c`.
Do not use the experimental HV sequence or connect 12 V to D6/PA0 until the
switch circuit is finalized and independently checked for break-before-make
operation, current limiting, shared ground, and safe target-power switching.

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
