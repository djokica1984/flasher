# Proposed seven-node UART system

**Design proposal, not a verified breadboard or permission to flash or
actuate.** It describes a new setup; it does not assert how the current
breadboard is wired. The user selected seven ATtiny1614 nodes, each with a
DRV8871 motor driver, a separate valve MOSFET and an AS5600, and a common
nominal 5 V logic supply. The specific motor, valve and module ratings still
need confirmation. No part of this design has been tested as a seven-node
system.

## Two separate phases on one Nano

1. For initial provisioning, the Nano runs the previously verified regular
   JTAG2UPDI master. Connect **one** ATtiny at a time: Nano D6 to its PA0/UPDI
   (physical pin 10), with compatible 5 V power and common ground. The proposed
   bootloader-specific provisioning profile is implemented but not
   hardware-validated. Do not use the ordinary `flash-platform attiny1614`
   command to install these images: it writes the standard application fuse
   settings.
2. After all seven bootloaders have been installed and independently verified,
   the Nano would run the separate experimental two-wire bridge. This is a
   different Nano program, not the verified JTAG2UPDI image. Preserve the
   archived verified master and its provenance; do not overwrite that file.
   The transition and both firmware images must be reviewed before any live
   use. UPDI remains individually accessible for recovery.

No high-voltage recovery circuit or operation is part of this proposal.

## Shared logic connections

For the 14-pin ATtiny1614 package, viewed from above with the notch at the top:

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

In the UART phase:

| Net | Nano | Every ATtiny1614 |
|---|---|---|
| Commands | D5, TX | PB3/RX, pin 6 |
| Replies | D6, RX | PB2/TX, pin 7 |
| Logic ground | GND | GND, pin 14 |
| Logic supply | regulated nominal 5 V | VDD, pin 1 |

Use unique bootloader and application addresses 1–7. The nodes' PB3 pins are
inputs. Only the addressed node may drive PB2 while replying; the others
must release it. The bridge enables its D6 internal pull-up, and the node
receiver configurations use internal pull-ups on PB3. These weak pull-ups,
the seven-node capacitive load, cable length, startup/reset behavior and
contention have not been electrically validated. Direct wires do not isolate
a failed or unpowered node. Do not connect any unpowered node or a different
voltage domain to an energized bus unless its power sequencing and input
ratings are established.

Place a 100 nF ceramic bypass capacitor close between pins 1 and 14 of **each**
ATtiny. The regulated 5 V supply must be rated for the Nano, seven nodes,
seven sensor modules and their actual loads on that rail. Check the Nano board's
power arrangement before connecting USB and any external 5 V supply; do not
parallel power sources without confirming that the board permits it. Motor and
valve loads must not be powered from an ATtiny pin or an unverified USB rail.
PA0/UPDI pin 10 remains separately accessible; PB0 pin 9 does not need an UPDI
selection switch for this arrangement.

## Connections for each of the seven actuator nodes

These are the pin functions in the existing DRV8871 actuator sketch, repeated
for every node; each node has its **own** AS5600 I2C bus.

| ATtiny pin | Connection |
|---|---|
| PA4, pin 2 | Valve MOSFET gate through an appropriate 100 ohm–1 kohm resistor |
| PA5, pin 3 | Active-low status LED cathode; LED anode through 1 kohm to 5 V |
| PA6, pin 4 | DRV8871 IN1 |
| PA7, pin 5 | DRV8871 IN2 |
| PB1, pin 8 | DRV8871 nSLEEP/enable |
| PA1, pin 11 | That node's AS5600 SDA |
| PA2, pin 12 | That node's AS5600 SCL |

For **each** sensor, connect GND to common ground and VCC only to a voltage
permitted by its actual breakout; the documented setup used 5 V. Use
appropriate SDA and SCL pull-ups to a voltage supported by both devices
(typically 4.7 kohm each if the module does not already provide suitable
pull-ups), plus local supply decoupling. Check the breakout's regulator,
pull-ups, magnet alignment and air gap. Do not join all seven identical-address
AS5600 I2C buses together.

For **each** DRV8871 module, connect IN1/IN2/nSLEEP as above, outputs to its
motor, ground to common ground and VM to an appropriately fused, rated motor
supply with the module manufacturer's specified decoupling. Provide a
hardware nSLEEP pull-down so the driver stays disabled during reset and
programming; verify whether the actual module already supplies one. Confirm
driver and motor voltage, stall current, thermal limits and current-limit
configuration. Do not assume the previous bench's load voltage or current
applies to new devices.

For **each** valve, the documented arrangement uses a low-side NMOS:

```text
PA4 -- gate resistor -- MOSFET gate -- gate pull-down (100 kohm) -- GND
MOSFET source -- GND
MOSFET drain -- valve negative
valve positive -- appropriately fused valve supply
flyback diode: cathode to valve positive, anode to MOSFET drain
```

Verify the actual MOSFET pinout and its guaranteed current, voltage, power and
5 V gate-drive ratings, and choose a diode rated for the coil and supply.
The previously mentioned BS170 is not automatically suitable for an unknown
valve. Check the valve's rated voltage and current before selecting a supply.
All relevant logic and load grounds must share the intended reference without
exceeding conductor, supply or module ratings.

Provide a readily accessible **physical load-power cutoff**, appropriate fuses,
and mechanically safe motor travel. A remote `STOP`, a serial response or
software timeouts are not an emergency stop. Hardware pulls and an independent
power cutoff are required considerations even though UART selection itself
does not inherently require external switching components.

## Remaining blockers

- The bootloader and UART application images compile, but target NVM, fuse,
  reset, interrupted-update and shared-bus behavior remain unverified.
- The bootloader-specific regular-UPDI provisioner, EEPROM initialization and
  fuse/read-back procedure have not been tested on hardware. Existing default
  flash commands can erase or disable the bootloader.
- The original comprehensive and nine-point scripts use the old transport.
  Their separate seven-node UART suite and cycle exist but have only been
  exercised with simulated nodes.
- Confirm each motor's voltage and stall current, each valve's voltage/current,
  exact DRV8871/sensor modules, MOSFET/diode ratings, 5 V supply capacity,
  fuses, cutoff and mechanical safeguards before finalizing a physical setup.
- All hardware steps, including programming and actuation, require explicit
  authorization after the software and design are ready. Simulated tests do
  not establish physical safety.

See [prototype status](ADDRESSABLE_UART_BOOT_EXPERIMENT.md) and the historical
[single-node DRV8871 wiring](ATTINY1614_NODE1_WIRING.md). The
[reproduction and recovery handoff](ADDRESSABLE_UART_REPRODUCING.md) records
the latest single-target signature result and the exact master-image variants.
