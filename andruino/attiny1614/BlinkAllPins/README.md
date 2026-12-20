# ATtiny1614: blink all GPIO except UPDI

This test drives all 11 regular GPIO pins HIGH for 200 ms, then LOW for 200 ms,
repeating together. PA0/UPDI is deliberately omitted.

| Port pin | ATtiny1614 DIP pin |
|---|---:|
| PA1 | 11 |
| PA2 | 12 |
| PA3 | 13 |
| PA4 | 2 |
| PA5 | 3 |
| PA6 | 4 |
| PA7 | 5 |
| PB0 | 9 |
| PB1 | 8 |
| PB2 | 7 |
| PB3 | 6 |

The test assumes the target is otherwise unloaded: it toggles every listed
GPIO, including PB0. Connect the Nano D6 programmer line only to ATtiny pin 10
(PA0/UPDI), with target power and a common ground. Do not connect this sketch's
GPIO outputs to other powered circuits during the test. Use a series resistor
with each LED or other indicator.

Copy the sketch to the Termux sketch root and flash it through the Android app:

```sh
REPO=/storage/emulated/0/Download/flasher
ROOT=/storage/emulated/0/Download/andruino
AF="$HOME/bin/andruino-flash"

mkdir -p "$ROOT/attiny1614"
cp -R "$REPO/andruino/attiny1614/BlinkAllPins" "$ROOT/attiny1614/"
bash "$AF" flash-sketch --platform attiny1614 \
  "$ROOT/attiny1614/BlinkAllPins/BlinkAllPins.ino"
```

Run `bash "$AF" devices` after reconnecting the Nano. If more than one
supported USB serial adapter is connected, add
`--usb-device /dev/bus/usb/001/CURRENT_PATH` to the flash command.
