# ATtiny85 Digispark bootloader and blink

This procedure is for the Digispark-style ATtiny85 board with USB and the
`P0`-`P5`, `5V`, and `GND` pads. The tested board reported ATtiny85 signature
`1E930B`; the installed Digistump core targets 16.5 MHz.

## 1. Prepare a Nano as an ISP programmer

The Nano's USB serial adapter must appear as a COM port in Windows. Close
Arduino Serial Monitor and other serial terminals before running the scripts.

Upload ArduinoISP to the Nano. The helper replaces the Nano's current sketch;
the explicit `-ReplaceSketch` flag and confirmation are intentional:

```powershell
.\tools\prepare_nano_isp.ps1 -Port COM8 -Processor atmega328old -ReplaceSketch
```

Use `-Processor atmega328` instead if the Nano has the newer bootloader. The
script defaults to `atmega328old`, which was used with the CH340 Nano in this
procedure. The ArduinoISP example path can be overridden with `-SketchPath`.

Connect the Nano to the target board:

| Nano pin | ATtiny85 board pad | ATtiny85 signal |
|---|---|---|
| D10 | P5 | RESET / PB5 |
| D11 | P0 | MOSI / PB0 |
| D12 | P1 | MISO / PB1 |
| D13 | P2 | SCK / PB2 |
| 5V | 5V | VCC |
| GND | GND | Ground |

Keep the target board's USB unplugged while ISP wiring is attached. Power the
target from the Nano's 5V pin, not VIN, and do not connect another power source
at the same time. If opening the Nano COM port resets the Nano instead of
starting ArduinoISP, add a 10 uF capacitor between the Nano's own RESET and
GND (`+` to RESET, `-` to GND); this is separate from Nano D10.

## 2. Install the Micronucleus bootloader

Run the bootloader script with the Nano's COM port:

```powershell
.\tools\flash_attiny85_bootloader.ps1 -Port COM8
```

It reads and checks the ATtiny85 signature before writing. It downloads the
pinned `t85_default.hex` Micronucleus image and verifies its Git blob hash
(`b59d46c92ae27d8082ef4c8f70dec2aaed5a1393`) before use. The matching
configuration sets low/high/extended fuses to `E1`/`DD`/`FE` for the
16.5 MHz Digispark profile. Reset and SPI programming remain enabled.
AVRDUDE verifies the flash and fuse writes. Installing a bootloader erases the
target's existing flash application.

The image and fuse settings come from the pinned
[Micronucleus firmware configuration](https://github.com/ArminJo/micronucleus-firmware/tree/bf7b91af215ff090fc8752c4aa6ca03b5ec4631b/firmware/configuration/t85_default)
and [release HEX](https://github.com/ArminJo/micronucleus-firmware/blob/bf7b91af215ff090fc8752c4aa6ca03b5ec4631b/firmware/releases/t85_default.hex).

## 3. Repeatably provision ATtiny85 devices over Nano ISP

After uploading ArduinoISP to the Nano once, leave it connected to the PC and
keep the target wired to the Nano's ISP pins. Keep the target USB unplugged.
For each ATtiny85, run the following command, then power down and swap in the
next device:

```powershell
.\tools\flash_attiny85_micronucleus_blink.ps1 -Port COM6 -Confirm:$false
```

Change `COM6` if the Nano uses a different COM port. The script compiles the
P1 blink sketch, verifies the pinned Micronucleus image, checks the target
signature before writing, installs the bootloader and its 16.5 MHz fuses, then
writes and verifies the sketch without erasing the bootloader. Each run erases
the target's existing flash application as part of installing Micronucleus.
The blink interval is one second on and one second off. Use `-WhatIf` instead
of `-Confirm:$false` to compile and check the connected target without writing.

## 4. Upload the blink sketch over USB

Remove all Nano-to-target ISP wires, unplug the Nano, and connect the ATtiny85
board directly to the PC with a data-capable USB cable. Then run:

```powershell
.\tools\upload_attiny85_blink.ps1
```

The script compiles
[`andruino/attiny85/DigisparkBlink/DigisparkBlink.ino`](../andruino/attiny85/DigisparkBlink/DigisparkBlink.ino)
for `digistump:avr:digispark-tiny` and uploads it with Micronucleus. If the
bootloader window has passed, unplug and reconnect the target while Micronucleus
is waiting. The sketch toggles P1 with one second on and one second off.

## Troubleshooting

- A USB upload timeout alone does not prove the bootloader is missing. Try a
  known data cable and another USB port first.
- A COM port that is busy is usually held by Serial Monitor or another serial
  terminal; close it and retry.
- `not in sync` when using the Nano usually means ArduinoISP is not running,
  the wrong Nano processor/bootloader was selected, or the ISP wiring/power is
  incorrect.
- If AVRDUDE reads `0x00FFFF`, `0xFF00FF`, or another signature instead of
  `1E930B`, it did not get a valid ATtiny85 response over ISP. Check target
  power, common ground, pin mapping, RESET, and wire contact. ATtiny85 uses
  SPI ISP, not JTAG. Do not use `-F` to bypass the signature check.
- PowerShell may label AVRDUDE's stderr output as `NativeCommandError`; use
  AVRDUDE's actual message and exit code to diagnose the failure.
- The bootloader script refuses to write if the target signature is not
  `1E930B`. Do not bypass this check or substitute fuse values for a different
  ATtiny85 board configuration.
