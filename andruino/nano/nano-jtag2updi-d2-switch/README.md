# Experimental D2-switched UPDI master

This Nano-only variant is copied from the verified strict master source. It
preserves the D6 JTAG2UPDI data pin and drives D2 LOW as an output during
initialization, enabling the active-low switch between Nano D6 and the target
UPDI pin. The verified source and its image are unchanged.

This variant does not operate the D3 switch and does not generate an HV pulse.
Keep the D3/HV path disconnected or hardware-disabled. D2 is high-impedance
during reset, so the switch circuit must remain off until firmware asserts D2.

The switch and the 10 kOhm series resistor have not been validated for UPDI
signal timing. The existing A2/A3 feedback divider is for static measurements
and must not load the UPDI data node during programming.

Build and flash through Andruino Flash:

```sh
AF="$HOME/bin/andruino-flash"
ROOT=/storage/emulated/0/Download/andruino
bash "$AF" flash-sketch --experimental-d2-updi-switch --platform nano \
  "$ROOT/nano/nano-jtag2updi-d2-switch/jtag2updi.ino"
```

The builder pins the Nano image SHA-256 to
`b916f814417d81d4d6ada259080eb92dd4a88dafdc6039046c9723d634ef14a4`.
