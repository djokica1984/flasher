# Windows ArduinoISP HEX uploader

`tools/arduinoisp_flash.py` is a Windows-only uploader for classic AVR
microcontrollers reachable through the ArduinoISP sketch's STK500v1 protocol.
Compile the sketch with Arduino IDE or Arduino CLI as usual, then pass the
resulting Intel HEX file to this tool. It does not compile sketches or replace
the Arduino IDE's board definitions.

This uploader uses the Windows COM port's existing 8N1 settings without
calling `SetCommState`. That is useful with USB-serial drivers that fail when
AVRDUDE or other serial libraries try to configure the port. Set the programmer
port to the requested baud in Arduino IDE Serial Monitor, then close the
monitor before running the uploader. The tool checks the live COM settings and
refuses to proceed if they do not match.

## Requirements and limitations

- Windows, Python 3.10+, and a working COM port for the Arduino running ArduinoISP.
- Standard ArduinoISP wiring: common ground, MOSI/MISO/SCK, and programmer D10
  connected to the target's RESET. Power the target appropriately.
- The programmer sketch and baud must agree. The standard ArduinoISP sketch
  uses 19200 baud; use `--baud` for a custom ArduinoISP build.
- The target must be a classic AVR supported by ArduinoISP's STK500v1
  implementation, with flash no larger than 128 KiB and page size 32, 64, 128,
  or 256 bytes. This is not a general uploader for SAMD, ESP32, or other
  non-AVR Arduino platforms.
- The tool writes flash only. Chip erase clears the bootloader; EEPROM may
  also be erased depending on the target's EESAVE fuse. It does not set fuses
  or write EEPROM.

## Identify the programmer's target

Close Serial Monitor, then query the target without writing flash:

```powershell
python .\tools\arduinoisp_flash.py identify --port COM6 --baud 19200
```

For an ATmega328P Uno or Nano, the expected signature is `1E950F`.

## Compile and flash a sketch

For example, compile Blink for an Uno into a known output directory:

```powershell
arduino-cli compile --fqbn arduino:avr:uno --output-dir .\build .\Blink
```

Then flash the generated HEX. The script checks the target signature, confirms
the image fits, erases the target, programs the required pages, and reads them
back for verification:

```powershell
python .\tools\arduinoisp_flash.py flash `
  --hex .\build\Blink.ino.hex `
  --port COM6 `
  --baud 19200 `
  --signature 1E950F `
  --flash-size 32768 `
  --page-size 128 `
  --eeprom-size 1024
```

Type `ERASE` when prompted. For a non-interactive run, add `--yes` to explicitly
allow chip erase. `--dry-run` validates the HEX and target parameters without
opening the COM port:

```powershell
python .\tools\arduinoisp_flash.py flash `
  --hex .\build\Blink.ino.hex `
  --port COM6 `
  --signature 1E950F `
  --flash-size 32768 `
  --page-size 128 `
  --dry-run
```

## Using another sketch or AVR board

The sketch's FQBN is used by Arduino CLI/IDE to compile the right code; the
uploader itself consumes only the generated `.hex`. Change the `--fqbn` and
sketch path for another AVR board, then supply that target's signature, flash
size, page size, and EEPROM size from its board/platform documentation. For
example, Arduino Nano ATmega328P uses the same signature and memory sizes as
Uno, though the FQBN determines clock and other compile settings.

Always run `identify` first and use the exact expected signature. A signature
mismatch stops before chip erase, and unsupported geometry values are rejected.
The uploader cannot infer whether valid-looking memory values are correct for
your board, so check them against the target's datasheet/platform definition.
The HEX must fit the target's application flash; this tool does not reserve a
bootloader section or restore a bootloader.
