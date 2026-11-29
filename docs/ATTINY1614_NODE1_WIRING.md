# ATtiny1614 Node 1: DRV8871, AS5600, and valve MOSFET

The matching firmware is
[`DRV8871AS5600Node1.ino`](../andruino/attiny1614/DRV8871AS5600Node1/DRV8871AS5600Node1.ino).
It builds with megaTinyCore 2.6.11 and has been flashed to Node 1 with
read-back verification. The earlier `I2C_ERROR 1`/low-SCL fault is no longer
present. Global `DISCOVER` and mode-switch response handling remain unreliable,
but the single-node runner bypasses them using addressed Node 1 checks.

This document describes the Nano/Uno D5 half-duplex bus, an ATtiny1614 node
with a DRV8871 motor driver, a BS170 valve switch, and an AS5600 encoder.

## Package reference

Viewed from above with the notch toward you:

```text
                 notch
           +-------------+
     VDD  1|             |14 GND
     PA4  2|             |13 PA3
     PA5  3|             |12 PA2
     PA6  4|             |11 PA1
     PA7  5|             |10 PA0 / UPDI
     PB3  6|             | 9 PB0
     PB2  7|             | 8 PB1
           +-------------+
```

## Power and grounding

- Nano/Uno 5 V to ATtiny physical pin 1, VDD.
- Nano/Uno GND to ATtiny physical pin 14, GND.
- Place a 100 nF ceramic capacitor between pins 1 and 14, close to the ATtiny.
- The Nano/Uno, ATtiny, AS5600, DRV8871, valve MOSFET, and external load grounds
  must be connected together.
- Do not power the valve or motor from physical pin 1. Use a supply rated for
  the actual load. Connect its positive supply only to the load/MOSFET or H-
  bridge side of the design.

## Optional PMOS UPDI isolation

- Nano/Uno D6 to AO3401 source.
- AO3401 drain to ATtiny physical pin 10/PA0/UPDI.
- ATtiny physical pin 9/PB0 to AO3401 gate.
- Put approximately 100 kOhm from physical pin 9/PB0 to GND.
- PB0 LOW enables UPDI; PB0 HIGH disables UPDI.

This is a proposed circuit only. Its electrical behavior and pin mapping have
not been validated. Confirm the actual component package pinout (Gate, Source,
Drain) and continuity with a meter with power removed before using it. The
verified one-node setup instead connects Nano/Uno D6 directly to PA0/UPDI; the
firmware's PB0 selection state does not prove that UPDI is electrically
isolated.

## Nano/Uno control bus

Nano/Uno D5 is the shared half-duplex line.

```text
Nano/Uno D5 --- 1 kOhm --- ATtiny physical pin 6 / PB3 / RX
Nano/Uno D5 --- 1 kOhm --- ATtiny physical pin 7 / PB2 / TX
```

There are no pull-up or pull-down resistors on this bus line. The master
firmware implements the idle pull-up. PB2's TX output is disabled while the
node waits for a command.

## Existing status indicator

- Physical pin 3/PA5 is active-low status LED.
- LED cathode to physical pin 3.
- LED anode to 1 kOhm resistor to the 5 V supply.

## Valve NMOS driver

Recommended ATtiny output: physical pin 2/PA4.

```text
physical pin 2/PA4 --- 100 ohm to 1 kOhm --- valve MOSFET gate
valve MOSFET gate --- 100 kOhm --- GND
valve MOSFET source --- GND
valve MOSFET drain --- valve negative/load terminal
valve positive/load supply --- valve positive terminal
```

Use the BS170 only within its guaranteed ratings at the ATtiny's 5 V gate
drive, including its drain-voltage and thermal limits. Fit a gate pulldown.
Add a flyback diode across the DC valve coil, cathode toward the positive
supply. Verify the exact MOSFET pinout and diode before connecting the coil.

## DRV8871 bidirectional motor driver

| Function | ATtiny pin | Physical pin | DRV8871 connection |
|---|---|---:|---|
| IN1 | PA6 | 4 | IN1 |
| IN2 | PA7 | 5 | IN2 |
| Sleep/disable | PB1 | 8 | nSleep, pulled high only when intentionally enabled |

Additional DRV8871 connections:

- Motor outputs to the motor.
- VM to the correctly rated motor supply through the board's recommended bulk
  and ceramic capacitors.
- Power and logic grounds common.
- Follow the board/data-sheet installation for VM decoupling and current-limit
  configuration; do not infer them from this table.

Firmware starts and ends both bridge inputs LOW. `nSleep` is LOW when stopped
and HIGH only while moving.

## AS5600 magnetic encoder

| Function | ATtiny pin | Physical pin | AS5600 connection |
|---|---|---:|---|
| SDA | PA1 | 11 | SDA |
| SCL | PA2 | 12 | SCL |
| Ground | --- | 14 | GND |
| Encoder supply | --- | --- | VCC, module-specific voltage rating |

The firmware uses software I2C on PA1/PA2. megaTinyCore's ATtiny1614 hardware
TWI default is PB1/PB0, which conflicts with the DRV8871 sleep and UPDI-select
signals in this wiring. The ATtiny1614 core rejects `Wire.pins(PIN_PA1,
PIN_PA2)`, so do not use that call for this board.

Use 4.7 kOhm SDA/SCL pull-ups to the AS5600 supply rail unless the module
already has suitable pull-ups. Supply the module only within its specification
and decouple VCC with 100 nF close to the module.

## Addressed node protocol

The Nano/Uno host syntax is `COMMAND <node> ...`. The firmware responds to:

```text
PING
STATUS
VERSION
VDD
MODE COMM|FLASH
SELECT 0..7
STOP
LED ON|OFF
BLINK <milliseconds>
VALVE ON|OFF
MOTOR OFF
MOTOR FORWARD <milliseconds>
MOTOR REVERSE <milliseconds>
MOVE FORWARD|REVERSE <counts>
MOTION_STATUS
READ_ENCODER
RESET_ENCODER
ANGLE
```

Examples through Android/Termux:

```sh
andruino-flash bus --usb-device "$NANO_USB" VDD 1
andruino-flash bus --usb-device "$NANO_USB" STATUS 1
andruino-flash bus --usb-device "$NANO_USB" ANGLE 1
andruino-flash bus --usb-device "$NANO_USB" READ_ENCODER 1
andruino-flash bus --usb-device "$NANO_USB" MOVE 1 FORWARD 100
andruino-flash bus --usb-device "$NANO_USB" MOTION_STATUS 1
andruino-flash bus --usb-device "$NANO_USB" VALVE 1 ON
andruino-flash bus --usb-device "$NANO_USB" VALVE 1 OFF
andruino-flash bus --usb-device "$NANO_USB" MOTOR 1 FORWARD 100
andruino-flash bus --usb-device "$NANO_USB" MOTOR 1 REVERSE 100
andruino-flash bus --usb-device "$NANO_USB" MOTOR 1 OFF
andruino-flash bus --usb-device "$NANO_USB" STOP 1
```

The angle is the AS5600 raw reading in the range 0..4095. The encoder position
is accumulated as wrapped signed counts and is resettable with `RESET_ENCODER`.
`VDD` reports ATtiny supply millivolts. Timed motor commands are capped at
2000 ms; valve ON is automatically stopped after 1000 ms. Encoder-counted
moves are limited to 2048 counts and stop on encoder loss, a 3-second encoder
stall, or a 60-second timeout. The node samples the encoder every 5 ms while
moving. `STATUS` includes output, encoder, UPDI, motion, target, and raw-angle
state.

## Safe bring-up sequence

1. Disconnect valve and motor power, leaving common grounds connected.
2. Verify Nano/Uno D5, PB2/PB3 resistors, UPDI wiring, VDD/GND, and load grounds.
3. Flash the matching strict master and node firmware with both load supplies
   disconnected; verify `PING 1`, `VDD 1`, and `STATUS 1`.
4. Verify `ANGLE 1` and `READ_ENCODER 1`, then rotate the magnet by hand and
   confirm readings change.
5. Before actuation, verify motor stall current against the configured DRV8871
   limit, valve coil current against the BS170's guaranteed 5 V gate-drive
   ratings, and the coil flyback diode and supply current limit.
6. Only then test one short valve pulse and one short motor pulse with the
   physical supply cutoff within reach.
7. `STOP` and USB communication are not emergency stops; use physical power
   isolation as the final safety control.

## Nine-point DRV8871 test

The test wrapper `nine_point_drv8871_node1.sh` flashes this Node 1 sketch,
checks the node VDD and AS5600, homes to absolute angle zero, visits nine
equidistant positions, and returns to zero while pulsing the valve at each
stopped point. It defaults to 100 ms valve pulses. It uses
`nine_point_l298_node1.sh` as its shared bus/motion runner, so install both
scripts in the same Termux directory. After returning through station 0, the
runner checks absolute angle again and corrects to within 8 counts if needed.

The Nano master must already run the strict-source image with both VDD and
MOVE forwarding and the 2048-count MOVE limit (SHA-256
`3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`).
The Android bridge must also be updated with the matching 1..2048 MOVE
validator; the older installed app rejects homing moves above 512 counts.
The prior combined image (`cfa66631...`) was flashed and read-back verified;
Node 1 responded to `PING`, and an earlier AS5600 read returned raw angle 1007.
Bus command framing was intermittent, so the response-matching master image
was flashed to the Nano and 16,920 bytes were read-back verified. The updated
Android bridge APK is installed. Addressed `PING`, `VERSION`, VDD, `STATUS`,
and `ANGLE` queries work; the latest safe preflight returned VDD 4982 mV and
raw angle 930, with motor/valve OFF. Global `DISCOVER` and mode-switch response
handling remain unreliable. The single-node runner verifies Node 1 with
addressed `PING`, assumes Node 1 is the only connected slave, and does not
require a global mode switch. The current node
sketch confirms encoder direction across two consecutive samples before
selecting a position target; it was built and directly flashed over Nano
D6/UPDI with all 8,179 bytes verified. The Nano master compares MOVE
acknowledgement tokens directly and accepts STATUS lines up to 127 bytes; its
17,030-byte image was read-back verified. Addressed bus communication works.
An earlier nine-point test completed with the 24 V supply kept on, ended at
angle 4095, and left both outputs OFF. On 2026-11-29, Node 1 was flashed
through the master's persisted FLASH/selection state; AVRDUDE verified all
8,179 flash bytes. The subsequent nine-point run had preflight VDD 4,902 mV,
visited all nine stations in both directions, and pulsed the valve 17 times
at 100 ms. Its return sweep ended 14 counts from absolute zero; a requested
14-count correction brought the shaft to raw angle 4090 (6-count error).
Final status was motor OFF, valve OFF, motion IDLE. The 24 V supply remained on.

Before running, verify only Node 1 is connected, it answers `PING`, motor/valve
outputs are OFF, and motor stall current is known with the DRV8871 current
limit set accordingly. The reported
approximately 100 mA running current is not the motor stall current. Confirm the BS170's guaranteed
ratings at 5 V gate drive, fit the valve flyback diode, keep the physical
cutoff reachable, and ensure the shaft can rotate without hitting a stop.
Once those checks are complete and the actuator supplies are deliberately
energized, run from Termux with the current Nano path reported by
`andruino-flash devices`:

```sh
bash ~/drv8871-test/nine_point_drv8871_node1.sh --no-flash \
  /dev/bus/usb/001/REPLACE_WITH_NANO_PATH
```

The runner uses the `andruino-flash` executable in `~/drv8871-test/bin/` and
verifies Node 1 directly with `PING`; it skips global discovery and mode
commands and assumes Node 1 is the only connected slave. The verified run
worked with the master retaining FLASH mode and Node 1 selected. For flashing,
if the explicit `--node 1` mode-switch request reports a stale response, verify
the persisted selection with `SELECT 1` and use `flash-platform` without
`--node`; the bridge then uses the master's persisted selection. Confirm the
firmware read-back before running motion.
`--no-flash` is appropriate only after confirming version
`ATTINY1614-DRV8871-AS5600-1` is installed. It does not make the cycle
non-actuating: the script homes the motor and pulses the valve at each station.

On 2026-11-29, Node 1 was flashed through the persisted-selection path; AVRDUDE
verified all 8,179 flash bytes. The nine-point test then ran with flashing
skipped, VDD measured 4,902 mV, and all 17 valve pulses completed at 100 ms.
The motor returned through all stations; a final 14-count correction brought
the shaft to raw angle 4090 (6 counts from absolute zero). Final status was
motor OFF, valve OFF, and motion IDLE. The 24 V supply was left on throughout.
