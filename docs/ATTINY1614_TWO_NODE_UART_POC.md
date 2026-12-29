# Two-node ATtiny1614 UART proof of concept

This is a software implementation and hardware-test plan for a direct FT232
to two-ATtiny1614-addressed UART bus. It replaces the Nano master and UPDI
control bus. It is **not** hardware-validated.

## Hardware status: 2026-12-29

### Node 1 standard-Optiboot address/preselection success

- Standard megaTinyCore Optiboot 472-byte image was written and verified on
  Node 1 through UPDI.
- Node 1 was flashed initially over UART with the addressed BlinkNode1
  application: 7026 bytes written and verified.
- `ping 1` returned `NODE 1 PONG`.
- `status 1` returned `NODE 1 STATUS COMM V=OFF M=OFF L=ON U=ON`.
- The addressed `1 BOOT` request returned `NODE 1 BOOT READY`.
- AVRDUDE then rewrote the same 7026-byte application at 115200 baud and
  verified all 7026 bytes.
- A subsequent PING again returned `NODE 1 PONG`, confirming that the
  application resumed after the addressed boot upload.

This is the verified Node 1 gate for the standard-Optiboot preselection
architecture. It does not add address filtering inside Optiboot and does not
claim that Node 2 or a seven-node shared TX bus has been tested.

### Source fix isolated

The custom bootloader source previously used a mixed or Optiboot-specific baud
formula and did not configure USART0 in the same order as megaTinyCore
Optiboot. The source now uses megaTinyCore normal USART mode:

- 16 MHz F_CPU
- 115200 baud
- `USART0.BAUD = 555`
- `USART0.CTRLB = RXEN | TXEN`
- default PB2/PB3 pin route
- TX high and PB2 output enabled before transmitting
- PB2 released to input/high impedance after transmitting

The final ELF disassembly confirmed that the output register writes `555`,
selects PB2/PB3, enables RX/TX, and emits startup `0x55` bytes. This source
fix is compiled and image-built, but has not yet been authorized or
hardware-verified.

The first one-node COM5 UPDI attempt established that:

- The ATtiny1614 signature read as `1E9422`.
- The POC boot and application images could be built.
- A combined boot/application HEX could be written and the helper could verify
  the written image.
- A separate 16 KB UPDI read-back did not match the combined expected image:
  61 bytes differed in the boot region (`0x02F3-0x0330`).
- The provisioner now requires an independent 16 KB read-back and refuses to
  report success if the combined image differs.
- Direct UART ping and bootloader identity queries did not produce valid
  application/bootloader responses.
- The node was restored to verified `Blink300` and the fuse8/application
  profile was set back to `0x00`.
- A later 115200 diagnostic build also passed independent full UPDI
  read-back, and PA5 boot-start blinking was observed.
- At 115200 UART, the node still returned no startup marker or valid PING:
  the probe observed only `0xFF` bytes plus a partial tail.
- PB2/PB3 wiring was confirmed as FT232 TXD -> PB3/pin6 and FT232 RXD
  <- PB2/pin7. PA0/UPDI was disconnected during UART testing.
- The latest POC was left installed by the user's decision; it was not
  restored by the software session.

Hardware UART upload, boot-entry behavior, TX release, and interrupted-write
recovery remain unverified. Do not provision a second node or treat the POC
bootloader as a release candidate.

## Purpose

The preferred implementation is now:

1. Start with verified megaTinyCore standard Optiboot.
2. Add application-side addressed boot-entry EEPROM state.
3. Add PB2 TX release and an external addressed selection utility.
4. Preserve STK500v1/AVRDUDE after the target has been selected.
5. Only then install the custom addressable overlay on node 1 and node 2.

The custom bootloader implementation is no longer the recommended active
path. It remains only as an experimental reference and must not be written
to hardware until the standard Optiboot baseline and address-selection gate
have been validated.

The proof of concept must demonstrate:

- Nodes 1 and 2 share one FT232 TX/RX pair.
- Only the selected node drives PB2/TX.
- Node 1 can upload without changing node 2.
- Node 2 can upload without changing node 1.
- An interrupted upload leaves a recovery bootloader available.
- UPDI remains individually usable as recovery.

## Shared wiring

Disconnect USB and power before rewiring.

| FT232 | Every ATtiny1614 |
|---|---|
| TXD | PB3/RX, physical pin 6, through each node's own 1 kOhm series resistor |
| RXD | PB2/TX, physical pin 7, through each node's own 1 kOhm series resistor |
| VCC | VDD, physical pin 1 |
| GND | GND, physical pin 14 |

Each ATtiny1614 should have a 100 nF ceramic bypass capacitor across pins 1
and 14. Keep PA0/UPDI, pin 10, individually accessible. Do not permanently
share UPDI.

At reset and power-up, both node applications and the bootloader must leave
PB2 in input/high-impedance state. Only an addressed response or bootloader
frame may enable PB2 as TX.

## Provisioning

Provision one chip at a time through UPDI. The FT232 V1350 uses separate
UPDI wiring:

| FT232 | Selected ATtiny1614 |
|---|---|
| TXD | 4.7 kOhm resistor -> PA0/UPDI, physical pin 10 |
| RXD | PA0/UPDI, physical pin 10 |
| VCC | VDD, physical pin 1 |
| GND | GND, physical pin 14 |

Build the node 1 and node 2 images without flashing:

```powershell
$avr = "$env:LOCALAPPDATA\Arduino15\packages\arduino\tools\avr-gcc\7.3.0-atmel3.6.1-arduino7\bin"
$cli = "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
& .\.venv\Scripts\python.exe .\tools\build-attiny1614-uart-poc.py `
  --avr-bin $avr --arduino-cli $cli --output-dir C:\build\attiny1614-uart-poc
```

The output directory must not already exist.

Each target contains:

- `bootloader.hex`
- `application.hex`
- `manifest.json`

For the one-node destructive provisioning test on COM5:

```powershell
& .\.venv\Scripts\python.exe .\tools\build-attiny1614-uart-poc.py `
  --avr-bin C:\Users\pc\AppData\Local\Arduino15\packages\arduino\tools\avr-gcc\7.3.0-atmel3.6.1-arduino7\bin `
  --arduino-cli "C:\Program Files\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe" `
  --output-dir C:\build\attiny1614-uart-poc

.\tools\attiny1614-uart-poc-provision.ps1 `
  -Port COM5 -Node 1 -BuildDirectory C:\build\attiny1614-uart-poc `
  -ConfirmErase -ConfirmOneNode
```

The bootloader and application are not hardware-approved. No included script
has hardware execution permission until the separate unsafe-confirmation
flow is used.

## Windows commands

Use the staged Node 1 test wrapper:

```powershell
# Compile addressed Node 1 application
.\tools\test-attiny1614-addressed-node1.ps1 -Port COM5 -Action compile

# Provision standard megaTinyCore Optiboot over UPDI
.\tools\test-attiny1614-addressed-node1.ps1 -Port COM5 -Action burn-optiboot -ConfirmErase

# Install Node 1 initially over standard Optiboot UART
.\tools\test-attiny1614-addressed-node1.ps1 -Port COM5 -Action install-node1

# Ping Node 1 at 2400 baud
.\tools\test-attiny1614-addressed-node1.ps1 -Port COM5 -Action ping

# Request BOOT and upload the replacement image at 115200 baud
.\tools\test-attiny1614-addressed-node1.ps1 -Port COM5 -Action upload
```

The custom POC is not the first implementation step. First restore and verify
standard megaTinyCore Optiboot, then add addressing.

For an application that already implements the addressed `BOOT` command,
use the Windows standard-Optiboot preselection utility:

Build the node 1 or node 2 application with the addressed boot feature:

```powershell
.\tools\build-attiny1614-addressed-optiboot.ps1 -Node 1 `
  -OutputDirectory C:\build\attiny1614-node1-addressed

.\tools\build-attiny1614-addressed-optiboot.ps1 -Node 2 `
  -OutputDirectory C:\build\attiny1614-node2-addressed
```

Then ping and upload:

```powershell
& .\.venv\Scripts\python.exe .\tools\attiny1614-addressed-optiboot.py `
  --port COM5 --unsafe-experimental ping 1

& .\.venv\Scripts\python.exe .\tools\attiny1614-addressed-optiboot.py `
  --port COM5 --unsafe-experimental upload 1 C:\build\BlinkNode1.ino.hex
```

The utility uses 2400 baud for the node application's `PING` and `BOOT`
commands, closes COM5, waits for the selected node's software reset, and
then starts megaTinyCore AVRDUDE at 115200 baud for that node. Nonselected
nodes keep PB2 in input mode and ignore the STK500v1 traffic.

For the custom POC, use one transport baud consistently:

```text
115200 baud
```

Build the images first, connect only the shared UART bus, and run:

```powershell
& .\.venv\Scripts\python.exe .\tools\attiny1614-uart-poc.py `
  --port COM5 --baud 115200 --unsafe-experimental ping

& .\.venv\Scripts\python.exe .\tools\attiny1614-uart-poc.py `
  --port COM5 --baud 115200 --unsafe-experimental status
```

Upload after the corresponding bootloader and application are provisioned:

```powershell
& .\.venv\Scripts\python.exe .\tools\attiny1614-uart-poc.py `
  --port COM5 --baud 115200 `
  --build C:\build\attiny1614-uart-poc `
  --unsafe-experimental upload --node 1

& .\.venv\Scripts\python.exe .\tools\attiny1614-uart-poc.py `
  --port COM5 --baud 115200 `
  --build C:\build\attiny1614-uart-poc `
  --unsafe-experimental upload --node 2
```

The upload utility asks the running application for `NODE n BOOT`, waits for
software reset, verifies the bootloader identity, writes 16-byte frames,
verifies each 64-byte page, verifies the complete application CRC, and requests
application restart.

## Protocol

Normal application commands use:

```text
1 PING
2 PING
1 STATUS
2 STATUS
1 BLINK 300
2 BLINK 300
```

Expected matching replies start with `NODE 1` or `NODE 2`. Nonmatching nodes
must remain silent.

The bootloader uses addressed CRC-framed commands:

```text
B1 I
B1 B <length> <crc>
B1 W <offset> <16-byte hexadecimal chunk>
B1 C
```

Every bootloader response has a CRC16 suffix. The begin frame invalidates the
application metadata before writes. The commit frame requires the complete
image length and CRC32 to match.

## Two-node test sequence

### Stage A: standard Optiboot baseline

1. Provision one ATtiny1614 with standard megaTinyCore Optiboot through UPDI.
2. Disconnect UPDI.
3. Upload a Blink HEX through PB3/RX and PB2/TX at 115200 baud.
4. Verify write/read-back and PA5 blinking.
5. Reflash the application repeatedly.
6. Stop if UART framing, clock, or PB2 release is not repeatable.

Only after Stage A passes should software addressing or a custom bootloader
be installed.

1. Use only one FT232, two ATtiny1614 boards, and load power off.
2. Provision node 1 once over UPDI, then node 2 once over UPDI.
3. Switch both nodes to the shared UART wiring.
4. Run `ping` and confirm only one PONG for each address.
5. Run `status` and confirm two independent replies.
6. Upload node 1. Confirm node 2 continues blinking and PING continues.
7. Upload node 2. Confirm node 1 continues blinking and PING continues.
8. Interrupt one upload. Confirm the selected bootloader remains reachable
   and a complete re-upload works.
9. Restore each node over UPDI if either NVM or reset behavior fails.

Do not proceed to actuation or seven nodes until these steps pass. The POC
does not prove reset timing, EEPROM preservation, target supply behavior,
payload integrity under real NVM, or electrical startup contention.
