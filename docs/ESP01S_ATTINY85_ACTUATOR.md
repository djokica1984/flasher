# ESP-01S and ATtiny85 actuator node

This is the first firmware stage for the proposed single-node system. The
ESP-01S and ATtiny85 together form **one logical actuator node**; only the ESP
is exposed to Wi-Fi or the Android command client:

- ESP-01S: Wi-Fi, MQTT, AS5600, position control, and command gateway.
- ATtiny85: DRV8871 input control, valve output, UART watchdog, and local VDD
  measurement.
- Node address exposed to the existing command interface: `1`.

The ESP reads the position of the motor driven by its paired ATtiny85. Pair-level
commands such as `MOVE 1 ...`, `STATUS 1`, and `STOP 1` are handled by the ESP,
which coordinates encoder feedback with acknowledged ATtiny85 output
commands. The ESP reports the pair's combined status, including both chips'
VDD readings. The ATtiny85 is not a separately addressable network node.

The initial ATtiny85 firmware is in
[`ActuatorNode1.ino`](../andruino/attiny85/ActuatorNode1/ActuatorNode1.ino).
It implements local UART diagnostics and bounded actuator commands. The
default build keeps physical outputs disabled. An optional output-enabled
build is used only for the resistor-protected LED test with real loads
disconnected. As of 2026-12-04, the ESP/ATtiny85 pair completed the timed
nine-point LED sequence over MQTT. The AS5600 I2C readout was also verified by
manually rotating its magnet; motor-driven position control and real
motor/valve hardware have not been tested. See the verified bench record at
the end of this guide.

## ATtiny85 pins and UART

This firmware targets the standard ATTinyCore ATtiny85 pin mapping:

| ATtiny85 signal | DIP physical pin | Firmware use |
|---|---:|---|
| PB5 / RESET | 1 | Keep RESET enabled for ISP |
| PB3 | 2 | UART RX from ESP GPIO1/TX |
| PB4 | 3 | UART TX to ESP GPIO3/RX |
| GND | 4 | Common logic and driver ground |
| PB0 | 5 | DRV8871 IN1 |
| PB1 | 6 | DRV8871 IN2 |
| PB2 | 7 | Valve MOSFET gate |
| VCC | 8 | Regulated 3.3 V |

Use 9600 baud, 8-N-1, crossed TX/RX, and a common ground. The two signal wires
provide separate TX and RX paths, but the ATtiny85 uses a software UART; the
protocol therefore uses one outstanding request at a time rather than
simultaneous transmissions. The ESP waits for each ATtiny85 response,
including heartbeat acknowledgements, before beginning another UART request.
Each request carries a sequence number and must receive a matching
acknowledgement. Add 100 nF decoupling close to the ATtiny85. Add external
pulldowns to both DRV8871 inputs and the valve MOSFET gate so the loads remain
off while the ATtiny85 is held in reset or unpowered.

The DRV8871 `nSLEEP` signal is not assigned an ATtiny85 GPIO because all five
non-RESET GPIOs are used. Confirm the exact carrier-board wiring. If `nSLEEP`
is not already held at its required active level, wire it as specified by that
board's datasheet; do not leave it floating. The two input pulldowns must keep
the motor stopped when `nSLEEP` is active.

The ESP uses GPIO0/GPIO2 for the AS5600 I2C bus, with pull-ups to 3.3 V. Verify
that the encoder board's pull-ups are also to 3.3 V, not 5 V.

| AS5600 connection | ESP-01S connection |
|---|---|
| VCC | Regulated 3.3 V |
| GND | Common ground |
| SDA | GPIO0 |
| SCL | GPIO2 |

Use 4.7 kOhm pull-ups from SDA and SCL to 3.3 V if the breakout board does not
already provide suitable pull-ups. Do not connect I2C pull-ups to 5 V. Center
the AS5600 magnet over the shaft and observe the sensor board's specified gap.

## Bench assembly overview

Wire the system as two supply rails with one shared ground. The 12 V rail is
for the actuators only; the ESP-01S and ATtiny85 need a regulated 3.3 V logic
rail. Do not join regulator outputs together:

```text
regulated 3.3 V  ---> ESP-01S VCC, ATtiny85 pin 8, AS5600 VCC
3.3 V ground    ---> ESP-01S GND, ATtiny85 pin 4, AS5600 GND,
                     DRV8871 GND, valve-supply negative

12 V positive   ---> DRV8871 VM, valve coil positive
DRV8871 OUT1/2  ---> motor leads
ATtiny85 PB0/1  ---> DRV8871 IN1/IN2
valve coil low  ---> N-MOSFET drain; MOSFET source ---> common ground
ATtiny85 PB2    ---> MOSFET gate through a small series resistor
```

Fit the flyback diode across a DC valve coil (cathode to +12 V, anode to the
MOSFET-drain/coil-low end) unless the valve or driver module already includes
verified suppression. Fit a gate-to-source pulldown and pulldowns on the two
DRV8871 inputs; a typical starting value is 10 kOhm, subject to the driver
board and MOSFET specifications. Add local decoupling at both MCUs and the
motor driver, and fuse the actuator supply/branches for the wiring and loads.
The motor and valve may share a 12 V supply only if it can handle their
combined current and transients.

The BS170 is not assumed to be suitable: use a MOSFET whose datasheet
guarantees sufficiently low on-resistance at 2.5/3.3 V gate drive, and whose
voltage/current/thermal ratings cover the actual valve. Do not leave DRV8871
`nSLEEP` floating. The design has no spare ATtiny85 pin for it; follow the
specific carrier-board datasheet and confirm how it is held enabled. Keep a
physical switch or cutoff in the actuator supply. MQTT STOP and firmware
timeouts are not emergency-stop hardware.

Mount the AS5600 magnet centered on the motor shaft and within the sensor
board's specified axial gap/alignment. This affects position accuracy and
must be checked mechanically; the sensor's I2C response alone does not prove
the magnet is correctly mounted.

For ESP-01S serial flashing, temporarily disconnect its UART wires to the
ATtiny85 and its I2C wires to the AS5600. The flash-mode GPIO0 strap pulls low,
whereas GPIO0 is the encoder SDA pin during normal operation. Disconnect the
12 V actuator rail and keep all loads off the board while flashing either
MCU.

## Safe ATtiny85 firmware stage

The current build keeps physical actuator outputs disabled by default. The
private ESP-to-ATtiny UART accepts sequence-tagged requests such as:

```text
@00001 PING
@00002 STATUS
@00003 VDD
@00004 HEARTBEAT
@00005 MOTOR FORWARD 100
@00006 VALVE ON
@00007 STOP
```

Requests and responses are newline-terminated. The ATtiny85 responds with the
same sequence, for example `!00003 NODE 1 VDD 3290 mV`. A repeated sequence is
rejected instead of executing a motor or valve action twice; after a missing
or mismatched response, the ESP should query status and reconcile the reported
motor/valve state. The firmware reads ATtiny85 VDD using the internal
bandgap; treat the value as an estimate until it is calibrated against a
multimeter. The hardware watchdog resets a stalled MCU, and while either
output is active the firmware stops both outputs if valid UART traffic is
absent for 500 ms. Motor runs are capped at 2 seconds and valve-on time at
1 second.

Compile with Arduino IDE's Arduino CLI and ATTinyCore 1.5.2:

```powershell
$arduinoCli = "$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
& $arduinoCli compile `
  --fqbn "ATTinyCore:avr:attinyx5:chip=85,clock=8internal,millis=enabled,TimerClockSource=default,LTO=enable,eesave=aenable,bod=2v7" `
  .\andruino\attiny85\ActuatorNode1
```

This selects the internal 8 MHz clock and the no-bootloader profile for ISP
programming. Compile does not set the clock fuses: use the matching ATTinyCore
profile when burning fuses, keep the 2.7 V brownout detection setting, and
leave the ATtiny85 `RESET` and SPI programming fuses enabled. Do not use the
existing Micronucleus upload script for this actuator firmware:
the Digispark bootloader assumes a different clock profile and uses PB3/PB4
for USB, which conflict with the runtime UART.

The installed system runs at 3.3 V. For ISP, either use a programmer with
verified 3.3 V target power and logic, or program the bare ATtiny85 at 5 V
while it is completely isolated from the ESP, AS5600, drivers, and every other
3.3 V component. Never connect a 5 V Nano signal or supply to the assembled
3.3 V system. The ATtiny85 ISP signals overlap the actuator pins: PB0/MOSI,
PB1/MISO, and PB2/SCK. Keep actuator supplies disconnected throughout ISP.

For a standalone ATtiny85 in an 8-pin DIP, the ISP header connections are:

| ATtiny85 DIP pin | ISP signal |
|---:|---|
| 1 / PB5 / RESET | RESET |
| 4 / GND | GND |
| 5 / PB0 | MOSI |
| 6 / PB1 | MISO |
| 7 / PB2 | SCK |
| 8 / VCC | Verified target supply; 3.3 V in the assembled system |

### Reproducing ATtiny85 programming with a Nano ISP

The verified bench used a Nano running the standard ArduinoISP sketch on
COM6, at 19200 baud, and a bare ATtiny85 isolated from the 3.3 V system. Change
COM6 to the port currently assigned to the Nano. Install Arduino AVR Boards
1.8.8 if it is not already present, then upload ArduinoISP; this replaces the
Nano's current sketch:

```powershell
& $arduinoCli core install arduino:avr@1.8.8
.\tools\prepare_nano_isp.ps1 -Port COM6 -Processor atmega328old -ReplaceSketch
```

For a Nano with the newer bootloader, use `-Processor atmega328`. Wire the
programmer to the standalone ATtiny85 DIP:

| Nano pin | ATtiny85 DIP pin |
|---|---|
| D10 | 1 / RESET |
| D11 | 5 / PB0 / MOSI |
| D12 | 6 / PB1 / MISO |
| D13 | 7 / PB2 / SCK |
| GND | 4 / GND |
| 5V | 8 / VCC, only for the isolated 5 V programming setup |

Do not connect the ESP, AS5600, motor driver, MOSFET, or any 3.3 V peripheral
while the Nano's 5 V is attached. Disconnect the actuator supply. If opening
the Nano COM port resets it instead of leaving ArduinoISP available, install
10 uF from the Nano's own RESET to GND (`+` to RESET); this is not the D10
wire.

First identify the chip without writing. Configure the Nano's COM port for
19200 baud in Serial Monitor, then close Serial Monitor before running the
uploader:

```powershell
python .\tools\arduinoisp_flash.py identify --port COM6 --baud 19200
```

Proceed only when the reported signature is `1E930B`. The ATTinyCore
`arduinoasisp` profile and no-bootloader FQBN below set the verified fuse
tuple `E2/D5/FF` (8 MHz internal clock, 2.7 V BOD, RESET/ISP retained). This
erases the old Micronucleus/blink firmware; it does not install Micronucleus:

```powershell
$tinyFqbn = "ATTinyCore:avr:attinyx5:chip=85,clock=8internal,millis=enabled,TimerClockSource=default,LTO=enable,eesave=aenable,bod=2v7"
& $arduinoCli burn-bootloader --fqbn $tinyFqbn `
  --programmer arduinoasisp --port COM6
```

Select one image built by `tools\build_esp01s_actuator.ps1`, then flash and
read it back for verification. The uploader erases the application area but
does not change fuses:

```powershell
$tinyHex = ".\build\esp01s-actuator\attiny85-safe\ActuatorNode1.ino.hex"
# For the LED-only bench instead, select:
# $tinyHex = ".\build\esp01s-actuator\attiny85-outputs-enabled\ActuatorNode1.ino.hex"
python .\tools\arduinoisp_flash.py flash `
  --hex $tinyHex `
  --port COM6 `
  --baud 19200 `
  --signature 1E930B `
  --flash-size 8192 `
  --page-size 64 `
  --eeprom-size 512 `
  --yes
```

Stop if identification fails or returns another signature. Do not use
AVRDUDE's `-F` override. Power off the Nano before removing the ATtiny85 and
reconnecting it to the ESP's 3.3 V rail. A USBasp may be used instead only if
its target voltage and I/O level are compatible with the isolated target.

The build can be tested with physical actuator outputs enabled using:

```powershell
& $arduinoCli compile `
  --fqbn "ATTinyCore:avr:attinyx5:chip=85,clock=8internal,millis=enabled,TimerClockSource=default,LTO=enable,eesave=aenable,bod=2v7" `
  --build-property "compiler.cpp.extra_flags=-DACTUATOR_OUTPUTS_ENABLED=1" `
  .\andruino\attiny85\ActuatorNode1
```

Do not flash or energize this build until the DRV8871 current limit, motor
stall current, valve coil current, MOSFET gate-drive suitability, flyback
protection, and hardware cutoff have been checked. The existing notes report
prior operation at a higher load-supply voltage, but do not establish the
12 V motor stall current or 12 V valve current for this build.

## Position and VDD responsibilities

The AS5600 is connected to the ESP, not the ATtiny85. The ESP must read the
single-turn 0..4095 angle, handle wraparound, and own the position-control
loop. The ATtiny85 only drives bounded motor/valve requests and enforces the
UART failsafe. The AS5600 does not report how many complete revolutions have
occurred; absolute multi-turn position is therefore unavailable after reset
unless the mechanism has an external reference or the application only needs
the angle within one revolution.

The existing command protocol has VDD queries for the master and each node.
The gateway preserves `VDD MASTER` (ESP supply) and `VDD 1` (ATtiny85 supply).
The MQTT retained status also reports `vdd_esp_mv` and `vdd_attiny_mv`; a null
ATtiny reading means the UART query failed. Both values are estimates of the
3.3 V logic rails, not measurements of the 12 V motor or valve supply. Calibrate
each against a multimeter before using it as a power-fault threshold.

## Pair command interface

The public address is always node `1`; the ESP and ATtiny85 are not separate
nodes. The gateway translates pair-level commands into sequence-tagged UART
transactions and only acknowledges outputs accepted by the ATtiny85. Its
accepted core commands are:

```text
PING 1
STATUS 1
VERSION 1
VDD MASTER
VDD 1
STOP 1
ANGLE 1
READ_ENCODER 1
RESET_ENCODER 1
MOTION_STATUS 1
MOVE 1 FORWARD 80
MOVE 1 REVERSE 80
MOTOR 1 FORWARD 500
MOTOR 1 REVERSE 500
MOTOR 1 OFF
VALVE 1 ON
VALVE 1 OFF
```

`DISCOVER`, `MODE COMM`, and `SELECT 1` reflect the one-node system. Commands
requiring hardware or modes this pair does not have (`MODE FLASH`, `UPDI`,
`BLINK`, and `LED`) return unsupported errors rather than pretending to perform
them. The standard `STATUS 1` response retains the existing command parser's
shape and includes motor, valve, encoder, motion, and angle data; query each
chip's VDD with its existing `VDD` command. The periodic MQTT status contains
both VDD values and `actuator_ok`.

The gateway currently stops actuators if Wi-Fi/MQTT disconnects, if the
encoder becomes unavailable during a move, if movement stalls, or if the
ATtiny85 heartbeat is lost. The ATtiny85 has its own 500 ms UART failsafe and
hard duration limits. The MQTT command request ID is cached to prevent a
re-delivered last request from actuating twice. These are software safeguards,
not a substitute for a physical emergency cutoff.

## Ordered commissioning and tests

Use this order so each stage can be checked before adding the next:

### Fresh-checkout recovery path

For a complete rebuild after replacing a computer or losing a firmware build:

1. Install Git and Arduino CLI 1.6.0. Use the Arduino IDE-bundled CLI if it
   reports that version, or download the Windows x86-64 release from the
   [official Arduino CLI 1.6.0 release](https://github.com/arduino/arduino-cli/releases/tag/v1.6.0).
   Clone the project branch:

   ```powershell
   git clone --branch feature/esp01s-attiny85-mqtt `
     https://github.com/djokica1984/flasher.git
   Set-Location .\flasher
   ```

2. Create the EMQX deployment/users described in step 4 below. Cloud accounts,
   broker users, passwords, Wi-Fi credentials, and the downloaded broker CA
   are external configuration; they are not stored in this repository.
3. Copy `secrets.example.h` to `secrets.h` and fill it with the new ESP MQTT
   username/password, broker host, port, and trusted CA. Keep `secrets.h`
   private. Copy the broker CA certificate to the Android shared-storage path
   used in step 5.
4. From the repository root, run the build script:

   ```powershell
   .\tools\build_esp01s_actuator.ps1
   ```

   It installs and verifies ATTinyCore 1.5.2, ESP8266 core 3.1.2, WiFiManager
   2.0.17, and PubSubClient 2.8.0; builds the safe outputs-disabled ATtiny85
   image and the ESP image; and writes `BUILD-INFO.txt` and `SHA256SUMS.txt`
   under `build\esp01s-actuator`. It requires Arduino CLI 1.6.0 and a local,
   configured `secrets.h`; that file is never included in the manifest. Use
   `-ArduinoCli <path>` if the CLI is not at its Arduino IDE default location.
   `-SkipDependencyInstall` is only for an environment where those exact
   package versions are already installed. The script does not flash devices
   or program fuses. The ESP `.bin` embeds its MQTT credentials; keep the build
   directory private and never commit or share that binary. For the LED demo,
   run `.\tools\build_esp01s_actuator.ps1 -BuildOutputEnabledTiny` instead;
   this builds both ATtiny85 variants and the ESP image.
5. Flash the selected ATtiny85 image and the ESP image using the procedures in
   sections 2 and 3 below. For the LED-only demonstration, choose the
   output-enabled ATtiny85 image and leave the DRV8871, MOSFET, motor, valve,
   and all actuator power disconnected. The build outputs are:

   ```text
   build\esp01s-actuator\attiny85-safe\ActuatorNode1.ino.hex
   build\esp01s-actuator\attiny85-outputs-enabled\ActuatorNode1.ino.hex
   build\esp01s-actuator\esp8266\ActuatorGateway.ino.bin
   ```

6. Reprovision the ESP Wi-Fi through `Andruino-Setup`, then run the Termux
   `PING`, `VERSION`, and `STATUS` checks in section 5 below. Run the nine-point
   command only with the output-enabled image and LED-only wiring. Successful
   MQTT status alone does not prove the ATtiny85 link, encoder, or actuators
   work. Use the commissioning checks below.

The optional `-BuildOutputEnabledTiny` switch creates an additional
output-enabled ATtiny85 HEX. It is not needed to recover the safe baseline.
That image can energize the three output pins. Use it only with
resistor-protected LEDs unless the hardware has passed the electrical review
in section 6. Restore the safe image before connecting real loads.

### 1. Prepare the tools

On Windows, the Arduino IDE installation used for the verified builds includes
Arduino CLI at:

```powershell
$arduinoCli = "$env:ProgramFiles\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"
& $arduinoCli version
```

Install the required board cores and ESP libraries if they are not already
present:

```powershell
& $arduinoCli config add board_manager.additional_urls `
  https://drazzy.com/package_drazzy.com_index.json
& $arduinoCli core update-index
& $arduinoCli core install ATTinyCore:avr@1.5.2
& $arduinoCli core install esp8266:esp8266@3.1.2
& $arduinoCli lib install "WiFiManager@2.0.17" "PubSubClient@2.8.0"
```

The recovery script enforces Arduino CLI 1.6.0 and these exact package
versions. If using the manual commands below, check `arduino-cli version`,
`arduino-cli core list`, and `arduino-cli lib list` before building.

The commands below assume the repository root is the current PowerShell
directory. If you have cloned the development branch, check it out before
building:

```powershell
git clone --branch feature/esp01s-attiny85-mqtt `
  https://github.com/djokica1984/flasher.git
Set-Location .\flasher
```

### 2. Flash the ATtiny85 safely (outputs disabled)

First assemble only the ATtiny85, decoupling capacitor, and a verified 3.3 V
ISP connection. Leave the 12 V rail, motor, valve, ESP UART, and driver
disconnected. Confirm DIP pin 1 orientation before applying power.
Before changing fuses, make sure the programmer can read the ATtiny85 device
signature and reports the expected target supply voltage.

Compile the default firmware and program the clock/BOD fuses for the internal
8 MHz clock and 2.7 V brownout level. ATTinyCore's “No bootloader” board
profile's burn step writes the matching fuses; it does not install
Micronucleus:

```powershell
$tinyFqbn = "ATTinyCore:avr:attinyx5:chip=85,clock=8internal,millis=enabled,TimerClockSource=default,LTO=enable,eesave=aenable,bod=2v7"
& $arduinoCli compile --fqbn $tinyFqbn `
  --output-dir .\build\attiny85 `
  .\andruino\attiny85\ActuatorNode1
& $arduinoCli burn-bootloader --fqbn $tinyFqbn --programmer usbasp
& $arduinoCli upload --fqbn $tinyFqbn --programmer usbasp `
  --input-file .\build\attiny85\ActuatorNode1.ino.hex
```

Replace `usbasp` with the programmer profile you actually use. The fuse step
is hardware-affecting; do not run it until the programmer, target voltage,
and ISP wiring are verified. Preserve RESET/SPI programming capability.
After flashing, read back/verify the device with the programmer if supported.
If the selected Arduino CLI version does not accept a precompiled
`--input-file` with that programmer, use its normal sketch-directory upload
instead:

```powershell
& $arduinoCli upload --fqbn $tinyFqbn --programmer usbasp `
  .\andruino\attiny85\ActuatorNode1
```

### 3. Assemble and flash the ESP-01S

Before powering the ESP, check the V1350 YP-05 adapter's 3.3 V logic setting
with a meter. The adapter UART connections are crossed:

| V1350 YP-05 | ESP-01S |
|---|---|
| TXD | RX / GPIO3 |
| RXD | TX / GPIO1 |
| GND | GND |
| 3V3 | VCC only if its regulator is adequate for ESP current peaks |

Power the ESP from one regulated 3.3 V source only. The adapter's 3.3 V jumper
sets its logic level and may not mean its 3.3 V power output can supply the
ESP. Tie grounds together if an external regulator powers the ESP; do not
connect the adapter's 3.3 V output at the same time.

For boot straps, keep CH_PD/EN high and GPIO2 high. To enter serial download
mode, hold GPIO0 low while resetting/powering the ESP, then release GPIO0
after it has entered the bootloader. GPIO0 must be high again for normal
startup. Reset with GPIO0 high after flashing.

Create a local `secrets.h` from the example and fill it with the broker values
in step 4 before compiling. Change `COM8` to the adapter's actual port:

```powershell
Copy-Item .\andruino\esp8266\ActuatorGateway\secrets.example.h `
  .\andruino\esp8266\ActuatorGateway\secrets.h
# Edit secrets.h locally; do not commit it.
$espFqbn = "esp8266:esp8266:generic:eesz=1M"
& $arduinoCli compile --fqbn $espFqbn `
  --output-dir .\build\esp01s-gateway `
  .\andruino\esp8266\ActuatorGateway
& $arduinoCli upload --fqbn $espFqbn --port COM8 `
  --input-file .\build\esp01s-gateway\ActuatorGateway.ino.bin
```

After upload, remove the GPIO0-to-ground strap and reset the ESP. If no WLAN is
provisioned, it opens the `Andruino-Setup` access point for WiFiManager. Join
that temporary network on the phone and enter the WLAN credentials. The phone
and ESP do not need to be on the same WLAN for remote commands, but both need
Internet access to the MQTT broker. If the device is moved to a WLAN with
different credentials, use the setup portal to provision that network.
The WLAN must allow DNS and outbound TLS to the broker on port `8883`;
WiFiManager does not solve captive-portal login or networks that block MQTT.

### 4. Create EMQX Cloud Serverless access

Create an EMQX Cloud account and a **Serverless** deployment in the EMQX
console. The account and deployment must be created by you; do not send account
passwords or MQTT passwords in chat. EMQX currently documents TLS-only
Serverless MQTT on port `8883`, standard MQTT topics, retained messages, Will
messages, and topic access control. This matches the gateway's existing MQTT
protocol, so no topic or message-format rewrite is needed.

Set the monthly spend limit to `$0` for initial testing, so use is restricted
to the free quota. The current plan lists 1 million session-minutes and 1 GB
of traffic per month, with a maximum of 10 publishes/second per client.
Monitor usage in the console; do not enable paid overage until you have
reviewed the pricing. EMQX documents that a Serverless deployment may stop
after 30 days without an active connection and may be deleted if it is not
reactivated within the following 30 days.

From the deployment overview, record its **host** and download its **CA
certificate**. Do not use the example CA, disable certificate verification,
or switch to plaintext MQTT. Follow EMQX's current
[Serverless setup guide](https://docs.emqx.com/en/cloud/latest/create/serverless.html),
[plan limits](https://docs.emqx.com/en/cloud/latest/price/plans.html), and
[ESP8266 TLS guide](https://docs.emqx.com/en/cloud/latest/connect_to_deployments/esp8266.html);
the console labels can change over time.

Under **Access Control / Authentication**, create distinct MQTT users and
passwords for the ESP gateway and the phone. Configure topic permissions for
the default device ID as follows:

| Client | Publish | Subscribe |
|---|---|---|
| ESP gateway | `andruino/v1/actuator-node-1/reply`, `andruino/v1/actuator-node-1/status` | `andruino/v1/actuator-node-1/cmd` |
| Phone | `andruino/v1/actuator-node-1/cmd` | `andruino/v1/actuator-node-1/reply`, `andruino/v1/actuator-node-1/status` |

The ESP needs permission to publish the retained status and its retained
offline Last Will to the status topic. The phone needs read permission on that
topic to observe live and retained status. Keep the ESP's fixed client ID
`andruino-actuator-node-1`; the command client generates a distinct ID for
each connection.

The default device ID is `actuator-node-1`, yielding these topics:

```text
andruino/v1/actuator-node-1/cmd
andruino/v1/actuator-node-1/reply
andruino/v1/actuator-node-1/status
```

Fill the ignored local `andruino/esp8266/ActuatorGateway/secrets.h` with the
deployment host, port `8883`, ESP username/password, and downloaded CA PEM as
escaped `\n` lines. Keep the phone's separate username/password and CA file in
Termux, not in the repository. The device ID and topic format stay unchanged.

After completing the broker setup and creating `secrets.h`, run
`tools\build_esp01s_actuator.ps1` from the repository root to build both safe
firmware images and record the selected CLI/core/library versions and hashes.
If you created a new broker deployment, set `ANDRUINO_MQTT_HOST`,
`ANDRUINO_MQTT_USERNAME`, and `ANDRUINO_MQTT_CA_FILE` when running the Termux
launcher; its existing values are defaults for the currently commissioned
deployment. For example:

```sh
ANDRUINO_MQTT_HOST='your-deployment-host' \
ANDRUINO_MQTT_USERNAME='your-phone-user' \
ANDRUINO_MQTT_CA_FILE="$HOME/storage/downloads/AndruinoActuator/emqxsl-ca.crt" \
bash tools/actuator_mqtt_termux.sh --watch-status
```

### 5. Install the Android command client and check communications

In Termux, install Git and Python, clone the feature branch, create a Python
virtual environment, and install the pinned Paho MQTT client:

```sh
pkg install git python
git clone --branch feature/esp01s-attiny85-mqtt \
  https://github.com/djokica1984/flasher.git
cd flasher
python -m venv "$HOME/.venvs/andruino-mqtt"
. "$HOME/.venvs/andruino-mqtt/bin/activate"
python -m pip install -r tools/requirements-actuator-mqtt.txt
```

Enable Termux storage access if it has not already been granted, then confirm
the copied CA is visible:

```sh
termux-setup-storage
test -r "$HOME/storage/downloads/AndruinoActuator/emqxsl-ca.crt"
```

The `actuator_mqtt_termux.sh` launcher sets the EMQX host, device ID, phone
username, and CA path. It reads a saved password from Termux's private home
directory, or prompts without echoing if no saved password exists. To save the
password once, use the launcher's hidden, double-entry setup:

```sh
bash "$HOME/storage/downloads/AndruinoActuator/actuator_mqtt_termux.sh" \
  --save-password
```

The password is stored as a mode-`600` file under
`$HOME/.config/andruino-mqtt/`, with the directory restricted to mode `700`.
It is not encrypted separately from Android's app-private storage; do not copy
it to shared Downloads, the repository, or another device. Use the same Termux
Android user account for setup and later commands. To rotate it, run
`--save-password` again; to remove it, run `--forget-password`.

```sh
bash tools/actuator_mqtt_termux.sh --command "PING 1"
```

With the ESP on WLAN and the ATtiny85 connected by crossed UART plus common
ground, run these **without the 12 V actuator supply**:

To confirm remote access over cellular, turn off Wi-Fi on the Android phone
while leaving mobile data enabled. The ESP can remain on its WLAN; both
clients connect outbound to EMQX, so no router port forwarding is required.

```sh
bash tools/actuator_mqtt_termux.sh --command "PING 1"
bash tools/actuator_mqtt_termux.sh --command "VERSION 1"
bash tools/actuator_mqtt_termux.sh --command "STATUS 1"
bash tools/actuator_mqtt_termux.sh --command "VDD MASTER"
bash tools/actuator_mqtt_termux.sh --command "VDD 1"
bash tools/actuator_mqtt_termux.sh --command "ANGLE 1"
bash tools/actuator_mqtt_termux.sh --command "READ_ENCODER 1"
```

In a second Termux session, enter the repository, activate the same virtual
environment there as well. Then start the persistent status watcher; the
launcher uses the saved password without prompting:

```sh
cd ~/flasher
. "$HOME/.venvs/andruino-mqtt/bin/activate"
bash tools/actuator_mqtt_termux.sh --watch-status
```

It prints each status payload and labels the broker's initial retained status
as `[retained]`; subsequent updates are labeled `[live]`. Leave it running
while testing commands. To test the Last Will, keep actuator power disconnected
and remove ESP power without gracefully disconnecting MQTT. Wait for the
broker to detect the lost connection; the watcher should then show an
`{"online":false}` status update. It may be labeled `[live]` in the current
watch session. Stop and restart the watcher to confirm the broker retained
that offline status; the new subscription should label it `[retained]`. Power
the ESP back on and verify that online status and then the combined sensor and
VDD readings arrive. Press Ctrl+C to stop the watcher.

Expected examples include `NODE 1 PONG`, a combined `NODE 1 STATUS ...`
response, and millivolt readings. VDD values are estimates: compare each
against a multimeter before using them diagnostically. Slowly turn the
AS5600 magnet by hand and verify `ANGLE 1` changes. `RESET_ENCODER 1` sets the
relative count to zero while the actuator is idle.

#### Timed nine-station LED demonstration

The MQTT client provides a timed LED demonstration based on the earlier
nine-point actuator cycle. It reads the AS5600 once at the start and once
after each timed motor step, reporting the sample alongside the station. It
does **not** wait for a target angle or use the reading to control movement.
Starting at assumed station 0, it takes eight 1-second forward steps to
stations 1-8, then eight 1-second reverse steps back to station 0. At each
station, the motor moves first, then the angle is sampled, then the valve LED
pulses (16 pulses total). Each valve pulse lasts 700 ms, followed by a 1-second
station pause. The test finishes with outputs off. If the sensor read fails,
the client warns and continues the timed LED test.

Use only resistor-protected LEDs on ATtiny85 pins 5/PB0, 6/PB1, and 7/PB2.
Connect the AS5600 to the ESP-01S as shown in the wiring table above.
Disconnect the DRV8871, MOSFET, motor, valve, and all actuator power. Start the
status watcher in one Termux session, then run this in another:

```sh
bash tools/actuator_mqtt_termux.sh \
  --nine-point-led-test --confirm-led-only
```

The client uses one MQTT/TLS connection, checks `STOP`, `PING`, `VERSION`, and
an idle `STATUS` before the sequence, acknowledges every command, and requests
`STOP 1` on completion, failure, or interruption. It retries an OFF/STOP
command once if its acknowledgement fails; active motor/valve commands are
never retried. If a STOP cannot be confirmed, remove system power. The explicit
`--confirm-led-only` flag is required; it is an operator confirmation, not an
electrical interlock.

For the shared-Downloads launcher used on Android, update both client files
from the PC repository before running the new option:

```powershell
adb push .\tools\actuator_mqtt_cli.py /sdcard/Download/AndruinoActuator/
adb push .\tools\actuator_mqtt_termux.sh /sdcard/Download/AndruinoActuator/
```

Then run:

```sh
bash "$HOME/storage/downloads/AndruinoActuator/actuator_mqtt_termux.sh" \
  --nine-point-led-test --confirm-led-only
```

Because the initial ATtiny85 firmware is deliberately compiled with outputs
disabled, these should return an explicit `ACTUATORS DISABLED` error:

```sh
bash tools/actuator_mqtt_termux.sh --command "MOTOR 1 FORWARD 200"
bash tools/actuator_mqtt_termux.sh --command "VALVE 1 ON"
```

That error is the expected safe result at this stage. If `PING` fails, check
the Wi-Fi portal, broker hostname/TLS certificate/time, credentials and ACLs,
then verify the ESP/ATtiny crossed UART wires, shared ground, 3.3 V levels, and
9600 baud firmware. Do not proceed to actuators just because MQTT itself
connects.

### 6. Enable physical outputs only after electrical review

Do not do this until the motor stall current, valve current, driver current
limit, `nSLEEP`, MOSFET gate-drive rating, flyback path, supply, and physical
cutoff have been confirmed. Secure the mechanism, keep people clear, and use
a current-limited bench supply and a low-risk test setup. Then build and flash
the output-enabled ATtiny85 firmware:

```powershell
& $arduinoCli compile --fqbn $tinyFqbn `
  --build-property "compiler.cpp.extra_flags=-DACTUATOR_OUTPUTS_ENABLED=1" `
  --output-dir .\build\attiny85-enabled `
  .\andruino\attiny85\ActuatorNode1
& $arduinoCli upload --fqbn $tinyFqbn --programmer usbasp `
  --input-file .\build\attiny85-enabled\ActuatorNode1.ino.hex
```

Reconnect the ATtiny85 outputs to the driver/MOSFET with their pulldowns
fitted. Verify the motor remains stopped at boot and after reset. Test the
valve only briefly (`VALVE 1 ON`, then `VALVE 1 OFF`); firmware limits an ON
period to 1 second. Test a secured motor with a short timed command, for
example `MOTOR 1 FORWARD 200`, followed by `MOTOR 1 OFF`. The firmware caps a
single motor request at 2 seconds and stops outputs if the UART heartbeat is
lost for 500 ms. Test position moves only after encoder direction and response
have been checked; begin with a small count such as `MOVE 1 FORWARD 20`.
Keep the physical cutoff accessible throughout testing.

## Verified bench results (2026-12-04)

- The ESP-01S image was built for `esp8266:esp8266:generic:eesz=1M`; its
  479,536-byte binary was written and verified. The safe ATtiny85 firmware is
  4,474 bytes; the output-enabled LED-test firmware is 4,732 bytes. The target
  signature was `1E930B`, and the fuse tuple was `E2/D5/FF` (8 MHz internal,
  2.7 V BOD, RESET/ISP retained). Credential-bearing ESP binaries and
  `secrets.h` are local-only and must never be committed.
- The ESP Wi-Fi was provisioned through the `Andruino-Setup` WiFiManager
  portal. Termux successfully sent MQTT `PING`, `STATUS`, and the full timed
  nine-station LED demonstration to node 1. The cycle completed all eight
  forward and eight reverse motor steps and 16 valve pulses with command
  acknowledgements; final `STOP` and `STATUS` confirmed motor and valve OFF.
- The user confirmed that only resistor-protected LEDs were connected and real
  loads and actuator power were disconnected. The remote test log confirms
  command/response behavior, but no visual observation of LED illumination
  was made remotely.
- The initial LED cycle was timed, not position-controlled, and had no AS5600
  connected; `ANGLE -1` was expected. In a subsequent run, the AS5600 was
  connected at 3.3 V with SDA on ESP GPIO0, SCL on GPIO2, and 10 kOhm pull-ups
  to 3.3 V. `ANGLE 1` returned numeric values. While manually rotating the
  magnet during the LED sequence, the samples changed and crossed the raw
  angle wrap (for example, 3494 followed by 252). This verifies I2C readout and
  wraparound reporting. Because the motor was represented by LEDs, the
  readings were not correlated with motor movement or stations; this does not
  verify calibrated angle accuracy, physical motion, or position control.
- The Termux launcher was tested with saved-password reuse, mismatch rejection,
  and removal. The real MQTT password was entered locally and is stored only
  in Termux's private app storage; it is not part of this repository.

The reproducible build script records the CLI version, installed packages,
source revision, and artifact SHA-256 values for each build. Before connecting
real loads, record the motor's 12 V stall current and the valve's coil current,
confirm the DRV8871 carrier's current-limit and `nSLEEP` wiring, verify the
valve's inductive flyback path and a MOSFET with specified low on-resistance at
3.3 V gate drive, and add a physical cutoff.
Confirm that the 12 V rail and regulated 3.3 V logic supply share ground but
cannot back-feed each other. If “2S” means a two-cell battery, its voltage is
not 3.3 V: use correctly rated regulation for the logic rail and a separately
verified 12 V load rail.

Finally, AS5600 is single-turn: this implementation can track wraparound
relative to its startup position, but cannot recover absolute multi-turn
position after reset. Choose whether station moves are modulo one revolution
or require a homing/reference sensor before relying on position-based motion.
