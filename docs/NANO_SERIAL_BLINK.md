# Nano serial LED controller

`andruino/nano/NanoMasterBlink/NanoMasterBlink.ino` is a small Nano sketch for
testing direct USB uploads and serial commands. It blinks the Nano's built-in
LED at 1 Hz by default and accepts `BLINK <Hz>` from 0.1 through 20.0 Hz, plus
`ON`, `OFF`, `STATUS?`, and `HELP`.

The sketch uses the Nano's USB bootloader for upload. The CLI's AVRDUDE recipe
uses `-D` to preserve the bootloader. Flashing replaces the ArduinoISP
application sketch currently on the Nano; ArduinoISP must be uploaded again
before the Nano can program another board over SPI.

After copying the sketch into shared storage and updating the Android app and
Termux CLI, use the device path reported by `andruino-flash devices`:

```sh
NANO_USB=/dev/bus/usb/001/002
andruino-flash flash-sketch --platform nano --usb-device "$NANO_USB" \
  /storage/emulated/0/Download/andruino/nano/NanoMasterBlink/NanoMasterBlink.ino
andruino-flash serial --usb-device "$NANO_USB" --baud 115200 "BLINK 2"
andruino-flash serial --usb-device "$NANO_USB" --baud 115200 "STATUS?"
```

The serial command opens the selected USB-serial port without toggling reset,
sends one newline-terminated command, and prints its single-line response.
