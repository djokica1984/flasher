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
It currently implements the local UART diagnostics and bounded actuator
commands. The ESP gateway and Termux MQTT command client are implemented as an
initial, not-yet-hardware-tested stage.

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
simultaneous transmissions. Each request carries a sequence number and must
receive a matching acknowledgement. Add 100 nF decoupling close to the
ATtiny85. Add external pulldowns to both DRV8871 inputs and the valve MOSFET
gate so the loads remain off while the ATtiny85 is held in reset or unpowered.

The DRV8871 `nSLEEP` signal is not assigned an ATtiny85 GPIO because all five
non-RESET GPIOs are used. Confirm the exact carrier-board wiring. If `nSLEEP`
is not already held at its required active level, wire it as specified by that
board's datasheet; do not leave it floating. The two input pulldowns must keep
the motor stopped when `nSLEEP` is active.

The ESP uses GPIO0/GPIO2 for the AS5600 I2C bus, with pull-ups to 3.3 V. Verify
that the encoder board's pull-ups are also to 3.3 V, not 5 V.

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

For ISP, use a programmer whose target power and logic signals are verified at
3.3 V. A standard 5 V Nano-as-ISP must not be connected directly to this
3.3 V target. The ATtiny85 ISP signals overlap the actuator pins: PB0/MOSI,
PB1/MISO, and PB2/SCK. Keep both 12 V load supplies disconnected during ISP
programming, and verify that the motor driver cannot energize the motor.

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

## MQTT setup and Termux client

Both the ESP and Android phone initiate outbound TLS connections to the same
publicly reachable MQTT broker. This avoids router port forwarding and keeps
working when the phone uses mobile data, but depends on Internet access and
the broker. Select a broker that provides MQTT over TLS (normally port 8883),
per-device username/password authentication, a current trusted root CA PEM,
and topic ACLs. Restrict the ESP account to this device's `cmd`, `reply`, and
`status` topics; use a different credential for the phone if the broker
supports it. Do not use an unauthenticated public broker or disable TLS
certificate validation.

1. Create a broker account and unique device/phone credentials. Note the TLS
   hostname, port, username, password, and the trusted root CA certificate.
2. Make a local copy of `secrets.example.h` named `secrets.h` in
   `andruino/esp8266/ActuatorGateway`. Replace the broker hostname, device and
   client IDs, username, password, and placeholder CA text. `secrets.h` is
   ignored by Git; never commit credentials. Put the complete root CA PEM in
   `MQTT_ROOT_CA_PEM`, preserving each line break as `\n` in the C string.
3. Install Arduino CLI's ESP8266 core and the tested libraries, then compile:

   ```powershell
   arduino-cli core install esp8266:esp8266
   arduino-cli lib install "WiFiManager@2.0.17" "PubSubClient@2.8.0"
   arduino-cli compile --fqbn "esp8266:esp8266:generic:eesz=1M" `
     --output-dir .\build\esp01s-gateway `
     .\andruino\esp8266\ActuatorGateway
   ```

   The installed Arduino core used for the current compile was ESP8266 3.1.2.
   The local `secrets.h` must exist for compilation; the example certificate
   is intentionally invalid and only shows the required format. The verified
   build uses about 41% of flash and 93% of IRAM, so check memory use after
   adding libraries or features.
4. Flash the resulting `ActuatorGateway.ino.bin` to the ESP-01S using the
   V1350 YP-05 USB-C-to-TTL adapter in its 3.3 V logic setting. Cross adapter
   TX/RX with ESP RX/TX and join grounds. The adapter's 3.3 V jumper selects
   logic level; do not assume its regulator can supply ESP Wi-Fi peak current.
   Use a regulated 3.3 V supply rated for the ESP's peak current if needed,
   with common ground, and do not connect the adapter's 3.3 V output and an
   external regulator output together.
5. To enter serial-flash mode, hold ESP GPIO0 low, keep GPIO2 and CH_PD/EN
   high, reset the ESP, then start the upload. Remove the GPIO0 strap and
   reset again for normal boot. During normal operation GPIO0/GPIO2 are the
   AS5600 SDA/SCL pins and must have 3.3 V pull-ups. Disconnect the ATtiny85
   and all 12 V loads while flashing until the board-specific boot wiring and
   signal levels have been verified.
   After putting the ESP into serial-flash mode and selecting the adapter's
   COM port, upload the compiled binary with:

   ```powershell
   arduino-cli upload --fqbn "esp8266:esp8266:generic:eesz=1M" `
     --port COM8 `
     --input-file .\build\esp01s-gateway\ActuatorGateway.ino.bin
   ```

   Replace `COM8` with the adapter's current port.
6. On first boot, connect the phone to the `Andruino-Setup` Wi-Fi portal and
   enter the current WLAN credentials. If the device cannot reconnect to a
   saved WLAN after it has moved, reboot it to open the setup portal again.
   This provisioning stores WLAN credentials on the ESP; it does not transmit
   them through MQTT.
7. Copy `tools/actuator_mqtt_cli.py` and
   `tools/requirements-actuator-mqtt.txt` to the phone. In Termux, install
   Python 3.10 or newer and the client dependency in a virtual environment:

   ```sh
   pkg install python
   python -m venv "$HOME/.venvs/andruino-mqtt"
   . "$HOME/.venvs/andruino-mqtt/bin/activate"
   python -m pip install -r requirements-actuator-mqtt.txt
   ```

   Set broker values in the Termux shell without putting the password in the
   command history. Copy the broker's trusted root CA PEM to a local file:

   ```sh
   export ANDRUINO_MQTT_HOST='broker.example.net'
   export ANDRUINO_MQTT_USERNAME='phone-user'
   export ANDRUINO_MQTT_DEVICE_ID='actuator-node-1'
   export ANDRUINO_MQTT_CA_FILE="$HOME/broker-root-ca.pem"
   read -rs -p 'Broker password: ' ANDRUINO_MQTT_PASSWORD
   printf '\n'
   export ANDRUINO_MQTT_PASSWORD
   ```

   Send one command per invocation:

   ```sh
   python actuator_mqtt_cli.py --command "PING 1"
   python actuator_mqtt_cli.py --command "STATUS 1"
   python actuator_mqtt_cli.py --command "VDD MASTER"
   python actuator_mqtt_cli.py --command "VDD 1"
   python actuator_mqtt_cli.py --command "MOVE 1 FORWARD 80"
   python actuator_mqtt_cli.py --command "STOP 1"
   ```

   The client subscribes to the pair's reply topic before publishing, uses a
   unique request ID, verifies the broker certificate, and prints only the
   matching response. The broker/device ID and credentials in the phone
   environment must match the ESP's local configuration.

## Still required before actuator testing

The firmware compiled successfully but has not been flashed or tested on
hardware. Keep `ACTUATOR_OUTPUTS_ENABLED` at its default `0`. Before enabling
the outputs or connecting loads, record the motor's 12 V stall current and the
valve's coil current, confirm the DRV8871 carrier's current-limit and
`nSLEEP` wiring, verify the valve's inductive flyback path and a MOSFET with
specified low on-resistance at 3.3 V gate drive, and add a physical cutoff.
Confirm that the 12 V rail and regulated 3.3 V logic supply share ground but
cannot back-feed each other. If “2S” means a two-cell battery, its voltage is
not 3.3 V: use correctly rated regulation for the logic rail and a separately
verified 12 V load rail.

Finally, AS5600 is single-turn: this implementation can track wraparound
relative to its startup position, but cannot recover absolute multi-turn
position after reset. Choose whether station moves are modulo one revolution
or require a homing/reference sensor before relying on position-based motion.
