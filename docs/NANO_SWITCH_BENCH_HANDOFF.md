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

## Current hardware information from the user

- The user reports that the 1 kOhm resistor wiring was modified after the
  earlier documented 2.2 kOhm / 1 kOhm divider and 2N7000 shunt arrangement.
- The exact current wiring has not yet been described. The user said they
  would provide it later.
- When asked, the user reported that the 12 V supply was still connected.
- Do not use the earlier diagram as a description of the current circuit.
  Wait for the user's wiring description before diagnosing D3/A3 topology.

The experimental firmware's HV selection remains deliberately locked. The
`@SET` test interface does not itself control or validate UPDI; the current
physical UPDI connection state is not recorded here.
