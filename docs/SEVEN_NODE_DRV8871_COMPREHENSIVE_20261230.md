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
