# ATtiny1614 Windows Optiboot reproduction

This procedure reproduces the tested single-target workflow with:

- FT232/V1350 USB-to-TTL adapter
- ATtiny1614
- megaTinyCore 2.6.11
- Windows PowerShell
- PA5/physical pin 3 blink applications

It supports two independent UPDI states: bootloader provisioning and recovery/application flashing through UPDI.

## 1. Install prerequisites

Install Arduino IDE 1.8.19 or use an Arduino IDE package containing:

- megaTinyCore 2.6.11
- the bundled SerialUPDI helper
- Arduino AVR Boards 1.8.8, providing AVRDUDE 6.3.0

Verify that the FT232 appears as a COM port in Windows Device Manager. Replace `COM5` below if Windows assigns another port.

The repository helper is:

```powershell
.\tools\attiny1614_windows.ps1
```

## 2. Compile the PA5 blink application

```powershell
.\tools\attiny1614_windows.ps1 -Action compile -Port COM5
```

The helper uses this Optiboot FQBN:

```text
megaTinyCore:megaavr:atxy4o
chip=1614
clocko=20internal
startuptimeopti=8
bodvoltage=1v8
bodmode=disabled
bootloaderuart=default
resetpinopti=UPDI
entrycond=all
```

The default application is `andruino/attiny1614/Blink300/Blink300.ino`.
Use `-Sketch` for another `.ino`.

## 3. UPDI rewiring

For bootloader or UPDI application writes, disconnect UART wires and install:

| FT232 | ATtiny1614 |
|---|---|
| TXD | 4.7 kOhm resistor to PA0/UPDI, physical pin 10 |
| RXD | PA0/UPDI, physical pin 10 |
| VCC | VDD, physical pin 1 |
| GND | GND, physical pin 14 |

Keep PB2/PB3 disconnected while UPDI is active.

## 4. Burn Optiboot

Preview and compile first:

```powershell
.\tools\attiny1614_windows.ps1 -Action compile -Port COM5
```

Then perform the destructive operation:

```powershell
.\tools\attiny1614_windows.ps1 -Action burn-bootloader -Port COM5 -ConfirmErase
```

This operation:

- Requires explicit `-ConfirmErase`.
- Requires a target signature of `1E9422`.
- Erases the target flash and lock bits.
- Writes the megaTinyCore `optiboot_txyz_all8sec.hex`.
- Verifies the write.
- Sets the 20 MHz internal-clock and PB2/PB3 Optiboot profile.

If `Burn Bootloader` was already performed in Arduino IDE, do not burn it again. Re-run UART upload for the application.

## 5. UART rewiring

For normal application uploads, remove UPDI wires and install:

| FT232 | ATtiny1614 |
|---|---|
| TXD | PB3/RX, physical pin 6 |
| RXD | PB2/TX, physical pin 7 |
| VCC | VDD, physical pin 1 |
| GND | GND, physical pin 14 |

Do not connect FT232 TXD to PB2 or RXD to PB3.

## 6. Upload the application through Optiboot

```powershell
.\tools\attiny1614_windows.ps1 -Action upload-uart -Port COM5
```

Within eight seconds after the upload starts:

1. Disconnect and reconnect ATtiny VDD, or otherwise generate a valid reset.
2. Leave the FT232 connected.
3. Wait for AVRDUDE's write and verification lines.

The helper invokes AVRDUDE with the megaTinyCore configuration and
`-c arduino -b 115200 -p t1614 -D` and verifies flash. The `-D` option disables
the chip-erase cycle; Optiboot application uploads must preserve the bootloader.

Do not use `Ctrl+Shift+U` for this test. That invokes SerialUPDI and bypasses Optiboot.

## 7. Upload the application through UPDI

Use UPDI wiring again and run:

```powershell
.\tools\attiny1614_windows.ps1 -Action upload-updi -Port COM5
```

This is a recovery/direct route. It writes the compiled application and verifies it when supported by the helper. It does not verify or preserve an installed bootloader.

## 8. Full from-scratch workflow

After verifying the wiring and compile, run:

```powershell
.\tools\attiny1614_windows.ps1 -Action full -Port COM5 -ConfirmErase
```

The helper does not rewire the hardware automatically. It prints the required rewiring boundary and pauses in `full` mode so you can change the wiring.

## 9. Known limits

- USB-to-TTL adapters must operate at 5 V logic compatible with the ATtiny supply.
- TXD/TXD and RXD/RXD cross-wiring is incorrect.
- A failed UART upload does not prove the bootloader is missing.
- A successful UPDI write does not prove the application starts.
- The script does not add address selection or shared-bus behavior.
- After bootloader installation, use UART for routine application updates and UPDI for recovery.
