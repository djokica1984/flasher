# Seven-node DRV8871 comprehensive test - 2026-12-30

## Purpose

This checkpoint records preparation for the complete seven-ATtiny1614
DRV8871/MOSFET/AS5600 configuration:

- Nodes 1-6 are actuator nodes with DRV8871 motor drivers and AS5600 encoders.
- Node 7 is the main-valve support node.
- Nodes 1-7 share the addressed 2400-baud UART and retain unique addresses.
- Nodes 1-6 are intended to execute the existing forward/reverse nine-point
  cycle at their respective mechanical stations.
- Node 7 is intended to exercise the main valve.

The 9-point cycle requires a real motor and a real AS5600 on each node.
The I2C/encoder and motor portions must not be interpreted as valid without
that hardware.

## Implemented software

- [`comprehensive-addressable-nine-point.ps1`](../tools/comprehensive-addressable-nine-point.ps1)
  builds and reflashes Nodes 1-7 with address-aware DRV8871 firmware, checks
  PING/STATUS, runs Nodes 1-6 through the 9-point cycle, pulses the Node 7
  valve, and restores STOP on all nodes.
- [`attiny1614-addressed-optiboot.py`](../tools/attiny1614-addressed-optiboot.py)
  provides PING, STATUS, BOOT, BLINK, AVRDUDE upload, and generic addressed
  UART command support.
- [`build-attiny1614-addressed-optiboot.ps1`](../tools/build-attiny1614-addressed-optiboot.ps1)
  accepts any `.ino.hex` name and can build the DRV8871 sketch for Nodes 1-7.
- [`test_addressed_optiboot_cli.py`](../tests/test_addressed_optiboot_cli.py)
  validates the addressed protocol and runner source behavior.

The runner is gated by `-ConfirmSharedBus` and has a `-SkipFlash` preflight
mode. No actuation command is issued before PING and software initialization
checks.

## Verified 2026-12-30

With COM5 and explicit hardware authorization:

- Shared-bus PING passed for Nodes 1-7.
- Nodes 1-7 were reflashed through addressed Optiboot.
- Every AVRDUDE write reported successful flash write and read-back verification.
- The Node 7 100 ms valve pulse completed:
  `NODE 7 VALVE PULSE DONE MS 100`.
- Node 7 then returned `MOTOR OFF`, `VALVE OFF`, and `MOTION IDLE`.
- A final STOP command was sent to Node 7.

## Hardware-blocked result

The 9-point test for Nodes 1-6 was not executed as a valid mechanical test.
The DRV8871 firmware reported AS5600 I2C failure on every node:

- Nodes 1-5: `ENCODER -999999`, `ANGLE 4096`, `I2C_ERROR 1`.
- Node 6: `ENCODER -999999`, `ANGLE 4096`, `I2C_ERROR 3`.
- Node 7: `ENCODER -999999`, `ANGLE 4096`, `I2C_ERROR 1`.

The runner therefore stopped before encoder calibration or motor motion.
This is the correct behavior: encoder count and angle limits are not usable
until real AS5600 modules are present and wired/identified, and the motor
9-point cycle has no meaning without the mechanical load and encoder feedback.

No motor is considered test-passed. The Node 7 valve pulse is not evidence
of 9-point motor operation.

## Android/Termux continuation

The repository's existing Android app owns USB permission and serial access.
The Termux CLI exposes the shared UART through `andruino-flash bus`.

After reconnecting hardware, enumerate the adapter:

```sh
andruino-flash devices
```

Use the current ephemeral USB path with the shared bus:

```sh
andruino-flash bus --usb-device /dev/bus/usb/001/NNN PING 1
andruino-flash bus --usb-device /dev/bus/usb/001/NNN STATUS 1
andruino-flash bus --usb-device /dev/bus/usb/001/NNN ANGLE 1
```

The final CLI currently recognizes bus commands directly, while the Windows
Python utility is used for the complete Optiboot write/verify flow. The next
Android/Termux implementation should add or complete one address-aware runner
that:

1. enumerates the ephemeral USB path;
2. preflights PING and STATUS for Nodes 1-7;
3. requires STOP on every node;
4. requires encoder availability before Node 1-6 motion;
5. flashes selected nodes through the Android-owned serial/AVRDUDE path;
6. executes each 9-point cycle only after explicit hardware authorization;
7. reserves Node 7 for the main-valve pulse/support sequence;
8. streams terminal `RESULT success` or `ERROR ...` logs and leaves outputs OFF.

The existing Android and result-log architecture is compatible with this
continuation. Live flashing and actuation must retain explicit confirmation
and load-cutoff gating.

## Concrete Android/Termux porting plan

### 1. Add a Termux runner

Create `tools/comprehensive-addressable-nine-point.sh` in the repository.
It should:

1. call `andruino-flash devices` and require exactly one adapter, or accept
   `--usb-device`;
2. require an explicit confirmation flag before flashing or motion;
3. build all seven DRV8871 HEX images in Ubuntu proot;
4. preflight PING/STATUS 1-7;
5. stop Nodes 1-7;
6. require encoder availability for Nodes 1-6 before entering the 9-point
   phase;
7. reserve Node 7 for valve/support commands;
8. use a result-log directory for each run and print terminal failures.

The runner must call `andruino-flash` rather than opening `/dev/tty*` directly.
The Android app remains the owner of USB permission, serial open/close,
AVRDUDE, and the USB file descriptor.

### 2. Extend the Android bus command allowlist

Add addressed `BOOT`, `ANGLE`, `MOTION_STATUS`, and `VALVE PULSE` support to
the Android service if it is to be a complete host-side test controller.
The existing `BUS_COMMAND_PATTERN`, `isExpectedBusResponse`, and
`NODE_STATUS_RESPONSE_PATTERN` lists must be updated together. `ANGLE` and
`MOTION_STATUS` are already present in the Android response parser, but the
`BOOT` and `VALVE PULSE` paths must be reviewed before using them.

Do not expose unrestricted serial text. Add one explicit command shape:

```text
BOOT [1-7]
ANGLE [1-7]
MOTION_STATUS [1-7]
VALVE [1-7] PULSE [1-1000]
```

The app must reject `BOOT` while motor/valve/motion output is active. The
node firmware already has this safety boundary for addressed `BOOT` and
`VALVE PULSE`.

### 3. Add addressed Optiboot reflash

The Android app can reuse the existing USB serial backend and existing AVRDUDE
arguments. The host sequence is:

1. send `<node> PING` at 2400 baud and verify `NODE <node> PONG`;
2. send `<node> BOOT` at 2400 baud and verify `NODE <node> BOOT READY`;
3. wait for the software reset and close the 2400-baud serial session;
4. run the bundled AVRDUDE at 115200 baud for that node's HEX;
5. verify flash read-back;
6. wait for the Optiboot/application transition;
7. reopen 2400 baud and PING the node again.

The Android service must keep USB permission and the USB descriptor through
the complete sequence. Do not let a shell or Termux process open a normal
serial port in parallel.

AVRDUDE must continue to own `-P` and USB selection. The caller must not be
allowed to override `-P` or select a serial path other than the Android-owned
device.

### 4. Build environment

Build application HEX images in Ubuntu proot with:

- megaTinyCore 2.6.11;
- Arduino CLI 1.2.2;
- the same ATxy4 Optiboot FQBN used by
  `build-attiny1614-addressed-optiboot.ps1`;
- the DRV8871/AS5600 node sketch;
- `ANDRUINO_UART_BOOT=1`;
- `ANDRUINO_UART_NODE_ADDRESS=<1-7>`.

Record the source SHA-256 and generated HEX SHA-256 for each node. Refuse
the run if the HEX is missing or if more than one `.ino.hex` is found.

### 5. Comprehensive runner phases

#### Phase A - transport preflight

- enumerate USB devices;
- PING Nodes 1-7;
- STOP Nodes 1-7;
- read STATUS and motion status;
- read ANGLE for Nodes 1-6;
- fail closed if encoder availability is unknown.

#### Phase B - application install

- ensure every node is idle;
- flash Nodes 1-7 one at a time;
- PING and STATUS after each write;
- verify that all remaining nodes remain responsive.

#### Phase C - Node 7 valve test

- stop Node 7;
- execute only a bounded, explicitly configured valve pulse;
- verify valve OFF and motor/motion OFF afterward;
- stop Node 7.

#### Phase D - Nodes 1-6 nine-point test

Run this phase only after real motors and AS5600 feedback are connected,
motor polarity and encoder sign are verified, power is fused, the travel is
mechanically safeguarded, and the physical load cutoff is accessible.

For each node:

1. reset/initialize encoder state;
2. verify motor and valve idle;
3. calibrate encoder direction with a small bounded move;
4. stop and return close to encoder zero;
5. pulse the valve according to the chosen station timing;
6. visit points 1-9 in forward direction;
7. return through points 8-0;
8. verify the final encoder/angle target within tolerance;
9. stop motor and valve.

The host runner must continuously poll `MOTION_STATUS`, stop on `FAULT`,
and stop on timeout. It must also clear all outputs on `EXIT`, `INT`, `TERM`,
or runner failure.

### 6. Termux commands

The final CLI interface should support a direct preflight and one gated runner:

```sh
andruino-flash devices
andruino-flash comprehensive-nine-point \
  --usb-device /dev/bus/usb/001/NNN \
  --preflight
andruino-flash comprehensive-nine-point \
  --usb-device /dev/bus/usb/001/NNN \
  --confirm-shared-bus \
  --confirm-actuation
```

Until the runner is implemented, the currently supported direct commands can
verify transport and node state:

```sh
USB_PATH=/dev/bus/usb/001/NNN
andruino-flash bus --usb-device "$USB_PATH" PING 1
andruino-flash bus --usb-device "$USB_PATH" STATUS 1
andruino-flash bus --usb-device "$USB_PATH" ANGLE 1
andruino-flash bus --usb-device "$USB_PATH" MOTION_STATUS 1
andruino-flash bus --usb-device "$USB_PATH" STOP 1
```

### 7. Android logging and result files

Preserve the existing request protocol:

- `START`
- informational `USB_DEVICE`, `BUS_COMMAND`, and `BUS_RESPONSE` lines;
- final `RESULT success`;
- final `ERROR ...`.

Use one request ID for the complete node reflash or full cycle. If a step
fails, the terminal log must identify the node, command, response, and
hardware state. Do not use success-shaped fallback messages.

### 8. Validation sequence

Before actuation:

1. run Android `lint`;
2. run focused Python runner tests;
3. run Android shared-bus PING/STATUS preflight;
4. add and run one-node addressed BOOT/reflash test;
5. verify the remaining nodes remain PONG-responsive;
6. test Node 7 valve with load power available only in a controlled scope;
7. test Nodes 1-6 encoder and motion one at a time;
8. run the complete 9-point cycle only after all six actuators pass.
