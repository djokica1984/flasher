# Nano D2/D3 to A2/A3 loopback test

This temporary bench sketch sets D2 and D3 independently and reports both
digital output states plus averaged analog readings on A2 and A3. It replaces
the Nano's current application firmware while installed.

These instructions are for a bare GPIO loopback only. The separate 12 V
divider/2N7000 bench wiring is described in
[`docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md`](../../../docs/EXTERNAL_HV_UPDI_EXPERIMENTAL.md);
do not treat this sketch as a 12 V UPDI switch controller.

Before flashing, disconnect the external switch drivers, target, and all 12 V
sources. Connect only Nano D2 to A2 and D3 to A3; optional 1 kΩ series
resistors are recommended. The sketch starts with both outputs HIGH.

Copy and flash the temporary sketch from Termux:

```sh
REPO=/storage/emulated/0/Download/flasher
ROOT=/storage/emulated/0/Download/andruino
AF="$HOME/bin/andruino-flash"

cp "$REPO/tools/andruino-flash" "$AF"
mkdir -p "$ROOT/nano"
cp -R "$REPO/andruino/nano/NanoPinLoopback" "$ROOT/nano/"
bash "$AF" flash-sketch --platform nano \
  "$ROOT/nano/NanoPinLoopback/NanoPinLoopback.ino"
```

Use the Termux CLI at 19200 baud to run the full HIGH/LOW matrix:

```sh
bash "$AF" serial --baud 19200 '@SET D2 0'
bash "$AF" serial --baud 19200 '@SET D2 1'
bash "$AF" serial --baud 19200 '@SET D3 0'
bash "$AF" serial --baud 19200 '@SET D3 1'
bash "$AF" serial --baud 19200 '@READ'
```

Each command reports D2/D3 logic levels and A2/A3 ADC counts. A LOW output
should read near 0 on its paired analog input; a HIGH output should read near
full scale. The displayed millivolts use a nominal 5000 mV reference.

This is a GPIO loopback test only. Do not reconnect the switch drivers or apply
12 V while using it. Reflash the required master firmware after the test. To
restore the updated external-HV experimental master:

```sh
mkdir -p "$ROOT/uno"
cp -R "$REPO/andruino/uno/uno-jtag2updi-external-hv" "$ROOT/uno/"
bash "$AF" flash-sketch --experimental-external-hv --platform nano \
  "$ROOT/uno/uno-jtag2updi-external-hv/jtag2updi.ino"
```
