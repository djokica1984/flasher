# ESP-01S blink with an Arduino UNO USB bridge

This folder contains a serial bridge sketch for the UNO and a separate blink
sketch for the ESP-01S. The UNO's USB serial port (expected to be `COM6`) is
the PC connection. Confirm the actual port in Device Manager before building
or flashing; the COM number can change.

## Wiring

Use a stable 3.3 V supply capable of at least 300 mA for the ESP-01S. Do not
power the ESP-01S from an UNO GPIO pin. Connect grounds together.

| UNO / level shifter HV side | ESP-01S side |
|---|---|
| D10 (SoftwareSerial RX) | TX |
| D11 (SoftwareSerial TX) | RX |
| D6 | IO0 |
| D7 | IO2 |
| GND | GND |
| regulated 3.3 V supply | VCC and EN/CH_PD |

The level shifter must be powered with HV=5 V and LV=3.3 V. Keep ESP IO2
HIGH during reset. Ensure EN/CH_PD and RST are pulled HIGH; use a reset
button or briefly pull RST LOW to reset the module.

## Build and upload the bridge to the UNO

Install Arduino CLI and the AVR core if needed:

```powershell
arduino-cli core install arduino:avr
arduino-cli compile --fqbn arduino:avr:uno "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\UnoEspBridge"
arduino-cli upload -p COM6 --fqbn arduino:avr:uno "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\UnoEspBridge"
```

The UNO must run this sketch for the D10/D11 software serial bridge to work.
The host and ESP link both use 9600 baud. The lower rate is intentional:
SoftwareSerial at 115200 baud is not reliable on the UNO's ATmega328P.

## Build the ESP-01S blink firmware

Install the ESP8266 Arduino core if needed:

```powershell
arduino-cli core install esp8266:esp8266
```

Compile for an ESP8266 Generic board with 1 MB flash:

```powershell
arduino-cli compile --fqbn esp8266:esp8266:generic:eesz=1M --output-dir "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\build" "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\BlinkESP8266"
```

## Enter flash mode and flash

1. Disconnect the UNO D6-to-ESP IO0 wire. D6 is actively driven HIGH by the
   bridge; do not ground IO0 while that wire is attached.
2. Pull ESP IO0 LOW with a jumper to GND, then reset or power-cycle the
   ESP-01S. Keep IO2 HIGH. Once reset has completed, IO0 may be released.
3. Use esptool to flash the generated image through the UNO bridge. With
   esptool 5.x:

   ```powershell
   esptool --chip esp8266 --port COM6 --baud 9600 write-flash 0x0 "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\build\BlinkESP8266.ino.bin"
   ```

   With esptool 4.x, use `esptool.py` and `write_flash` instead:

   ```powershell
   esptool.py --chip esp8266 --port COM6 --baud 9600 write_flash 0x0 "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\build\BlinkESP8266.ino.bin"
   ```

4. If the ROM handshake times out, repeat the GPIO0-low reset sequence and
   retry. Verify `COM6` is the UNO, and close Arduino Serial Monitor or any
   other program using that port.
5. After flashing, remove the IO0-to-GND jumper, reconnect D6 to IO0, and
   reset/power-cycle the ESP-01S for normal boot.

The blink sketch toggles an external LED on ESP GPIO2; it does not blink the
ESP-01S power LED. For boot-safe wiring, connect 3.3 V through a 1 kOhm
resistor to the LED anode, then connect the LED cathode to GPIO2. GPIO2 is
the LED's current sink and is HIGH during the ESP boot strap.

## Control the LED from a PC terminal

The ESP sketch listens on its UART at 115200 baud. With the USB-to-TTL
adapter, connect adapter TXD to ESP RX, adapter RXD to ESP TX, and share GND.
Use 3.3 V logic. Select the adapter's current COM port in a serial terminal,
set 115200 baud, and send each command with a newline:

```text
ON
OFF
BLINK 2
```

`BLINK 2` means two complete on/off cycles per second. Frequencies from 0.1
through 20 cycles per second are accepted. The controller starts with the
LED off; `ON` and `OFF` cancel blinking. The terminal receives `OK` or `ERR`
responses.

The UART uses ESP GPIO3/RX and GPIO1/TX, so disconnect the UNO UART and any
other UART transmitter while using the USB-to-TTL adapter. Keep IO0 HIGH when
resetting for normal operation, and keep IO2 HIGH during reset.

## Send LED commands wirelessly between two ESP-01S modules

Use the ESP-NOW sketches in `EspNowSerialSender` and `EspNowLedReceiver`.
The PC-connected ESP runs the sender; the other ESP runs the receiver. Both
use ESP-NOW channel 1, so no Wi-Fi router or MAC-address configuration is
needed. The sender broadcasts LED commands; use this unencrypted broadcast
version for the LED demonstration only, not for motor or valve control.

Compile each sketch for ESP8266 Generic with 1 MB flash:

```powershell
arduino-cli compile --fqbn esp8266:esp8266:generic:eesz=1M "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\EspNowSerialSender"
arduino-cli compile --fqbn esp8266:esp8266:generic:eesz=1M "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\EspNowLedReceiver"
```

Flash the sender to the ESP connected to the PC, then temporarily connect the
receiver ESP to the USB-to-TTL adapter and flash its sketch too. For each
module, hold IO0 LOW while resetting it, with IO2 and EN HIGH. After flashing,
remove the IO0 ground and reset with IO0 HIGH.

With the sender running, use the PC serial console at 115200 baud and send
`ON`, `OFF`, or `BLINK 2`. The sender reports `QUEUED` when ESP-NOW accepts a
packet; that is not an end-to-end acknowledgment from the receiver.

### Python command console

Install pyserial if it is not already available, close Arduino Serial Monitor,
then run the interactive console:

```powershell
py -m pip install pyserial
py "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\esp_serial_console.py" --port COM5
```

Enter `ON`, `OFF`, `BLINK 2`, or `HELP` at the prompt. `EXIT` closes the
console and releases the COM port. The script validates blink rates before
sending commands and prints the ESP's response.

## Control one ESP directly over Wi-Fi

You can use the receiver without the ESP-NOW sender or a serial connection
during operation. The PC and ESP-01S must be on the same 2.4 GHz Wi-Fi
network. This uses plain HTTP, so use it only on a trusted local network;
the token is not encrypted in transit. This example is for the LED demo, not
motor or valve control.

1. Copy `WifiCredentials.example.h` to `WifiCredentials.h` in the
   `EspWifiLedReceiver` folder. Edit the copy with your exact Wi-Fi SSID and
   password. Set `COMMAND_TOKEN` to a unique random value of at least 16
   characters. Keep `WifiCredentials.h` private; it is ignored by Git.
   Generate one in PowerShell with:

   ```powershell
   py -c "import secrets; print(secrets.token_urlsafe(24))"
   ```

2. Compile the Wi-Fi receiver:

   ```powershell
   arduino-cli compile --fqbn esp8266:esp8266:generic:eesz=1M "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\EspWifiLedReceiver"
   ```

3. Flash this sketch to the ESP-01S that will control the LED, using the
   USB-to-TTL adapter and the usual flash-mode wiring (IO0 LOW during reset).
   After flashing, remove the IO0 ground and reset with IO0 HIGH.

4. Find the ESP's IP address in your router's connected-device list
   (`esp01s-led`) or from its startup message over the adapter's serial
   monitor at 115200 baud. Reserve that address in the router so it stays
   stable. The adapter can then be disconnected.

5. Save the same token in `EspWifiLedReceiver\WifiToken.txt` (one line) and
   start the console with:

   ```powershell
   py "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\esp_wifi_console.py" --host 192.168.1.50 --token-file "C:\Users\pc\OneDrive\Desktop\flash\docs\UnoEsp\EspWifiLedReceiver\WifiToken.txt"
   ```

   Replace `192.168.1.50` with the ESP's address. Enter `ON`, `OFF`, or
   `BLINK 2` as before. This Python console uses only the standard library;
   it does not need `pyserial`.

The Wi-Fi receiver firmware is separate from the ESP-NOW receiver firmware.
Flash the sketch matching the method you intend to use.
