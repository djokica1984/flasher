# ATtiny1614 Optiboot power-cycle finding

Recorded: 2026-12-29.

## Result

The PA4/PA5/PA6/PA7 Blink sketch flashed and verified successfully through
Optiboot UART:

- 1494 bytes written.
- 1494 bytes read back and verified.
- AVRDUDE ended with `avrdude done. Thank you.`

## Important timing finding

The upload was not started deterministically with the first power-cycle.
The successful sequence required two power-cycles:

1. Power-cycle before launching the upload.
2. When AVRDUDE entered its retry/synchronization stage, power-cycle again.

The first script attempt did not enter Optiboot in time or stayed outside the
synchronization window. The second power-cycle occurred after retrying had
started and then the same upload continued successfully.

## Interpretation

This is evidence that:

- Optiboot was installed.
- Optiboot could accept AVRDUDE STK500v1 traffic.
- The current Windows helper does not coordinate reset timing accurately.
- A power-cycle is not presently synchronized with script launch.

It is not evidence that the Optiboot window is reliable for unattended or
addressable flashing yet.

## Required next implementation

The utility must support a split workflow:

1. Close or release the COM port.
2. Print a clear command to power-cycle the target.
3. Wait for the user to confirm the power-cycle.
4. Open COM5 and start AVRDUDE immediately.
5. Record the exact start time and any sync retries.

The upload helper should not claim readiness merely because a power-cycle was
requested. It must require an explicit confirmation from the user or an
automated reset mechanism.

For the final addressable system, automatic reset/entry handling or a
predictable software reset path is required rather than manual timing.
