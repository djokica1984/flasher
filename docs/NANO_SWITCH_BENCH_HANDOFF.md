# Nano switch bench handoff

Updated 2026-12-19 21:15 UTC. This note preserves the latest reported test
data and the user's preferences for continuing the Nano switch work. It does
not infer the current breadboard topology.

## Collaboration preferences

- Follow the user's specific test request closely and efficiently. Avoid
  broad, speculative circuit analysis when the user asks for commands or a
  reading interpretation.
- Do not infer the current wiring from older descriptions or ADC results. The
  user will describe the breadboard when they want wiring analysis.
- Avoid generic instructions to disconnect and reconnect breadboard wiring;
  the user considers accidental reconnection errors a significant risk to the
  microcontrollers. Recommend only targeted, necessary changes based on known
  wiring and a concrete issue.
- The user's priority for this hobby setup is avoiding damage to the Nano,
  ATtiny, and other components. They describe the supplies as low power, up to
  24 V, with enclosed low-power motors and valves. Keep advice proportional
  and focused on relevant component/input limits.

## Test interface

The reported `@SET` responses use the `NanoPinLoopback` serial interface at
19200 baud. `@SET D2 0|1` and `@SET D3 0|1` write raw LOW/HIGH levels to those
Nano pins and report ADC readings for A2/A3. They are not commands to the
experimental external-HV firmware and do not establish how the attached
hardware is wired.

## Latest reported readings

Termux output from 2026-12-19 20:56 UTC:

| Command | D2 / A2 | D3 / A3 |
|---|---|---|
| `@SET D2 0` | D2=0, A2=982 (4800 mV) | D3=1, A3=1023 (5000 mV) |
| `@SET D2 1` | D2=1, A2=22 (108 mV) | D3=1, A3=1023 (5000 mV) |
| `@SET D3 0` | D2=1, A2=0 (0 mV) | D3=0, A3=788 (3851 mV) |
| `@SET D3 1` | D2=1, A2=22 (108 mV) | D3=1, A3=1023 (5000 mV) |

These are firmware ADC estimates using a nominal 5000 mV reference; 1023 is
the ADC's full-scale code, not an independent voltage measurement. D2 still
shows a clear change at A2. D3/A3 readings differ from the earlier
2N7000/divider observations in
[`EXTERNAL_HV_UPDI_EXPERIMENTAL.md`](./EXTERNAL_HV_UPDI_EXPERIMENTAL.md).

## Current user-reported recovery wiring (2026-12-20)

- Nano D6 carries the UPDI data signal to the target through the D2 switch.
  Nano D5's control-bus signal is not connected or used for this direct-flash
  setup.
- Nano D2 controls the data switch between D6 and target UPDI through a 10 kOhm
  series resistor; D2 LOW connects it.
- Nano D3 controls the reported 12 V branch through a separate 10 kOhm series
  resistor to target UPDI; D3 HIGH enables it.
- Nano D7 controls two back-to-back AO3401 PMOS devices with common sources
  and drains toward +5 V and target VDD. Their gates are tied to D7 with a
  10 kOhm pull-up to +5 V; target VDD was confirmed off by the user. D7 LOW
  enables target VDD.
- The user reports observing the D3 pulse with an oscilloscope at target UPDI.
  The numerical amplitude/duration and capture are not recorded here, and
  the waveform has not been independently verified. The exact D3 gate-driver
  topology is also not confirmed in this handoff.

The experimental firmware maps D2/D3/D7 with those reported polarities.
The `@SET` test interface does not control or validate the recovery sequence.
Earlier divider and shunt readings are historical and do not verify the
current 12 V switch path.
