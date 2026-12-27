# Addressed UART bootloader prototype

**Software-only prototype; do not install or operate it on hardware.** This is
not a completed replacement for the verified UPDI workflow. No Nano or
ATtiny1614 hardware has been operated to validate it.

The proposed separate Nano bridge uses D5 to drive the nodes' PB3/RX and D6
to receive from their shared PB2/TX. Each node needs a distinct address.
Unselected nodes must leave TX high impedance; suitable bus biasing, voltage
compatibility, reset behavior and electrical contention remain unverified.
UPDI must remain separately available for initial installation and recovery.
Never replace the verified master with this experimental bridge.

The prototype reserves flash below `0x1000` for the bootloader, application
flash at `0x1000..0x3fff`, and EEPROM bytes 240..247 for update metadata and
the boot request. These settings, the required fuses, and AVR NVM behavior
have not been validated on the target. Normal UPDI flash commands can erase or
disable a bootloader: **do not use `flash-platform attiny1614` or other
chip-erase operations on provisioned nodes** without a separately verified
recovery procedure.

The bootloader and uploader exchange addressed, CRC-protected lines. A begin
request invalidates the application metadata, followed by ordered 16-byte
chunks, page read-back and a full-image CRC before commit. Lost acknowledgments
are errors, not automatic retries; a new upload must restart from the beginning.
On reboot an invalid image is intended to remain in the bootloader. This is
only a design goal until target NVM, reset, watchdog and interrupted-write
behavior have been validated. Matching a node address does not establish that
there is only one device with that address.

The experimental build also supports the real
[`DRV8871AS5600Node1`](../andruino/attiny1614/DRV8871AS5600Node1/)
application at addresses 1–7. Its feature-gated `BOOT` command declines while
its motor, valve or motion state is active. This does not establish that
physical actuators are safe, especially during reset or power loss; external
fail-safe circuitry and application-specific interlocks must be assessed
separately. Existing builds without the feature flag retain their original
behavior.

The bridge forwards individual node commands and update frames; it does not
implement the verified master's discovery, mode, selection or UPDI operations.
The separate UART suite addresses the seven nodes individually and optionally
uploads their applications and runs the nine-position actuator cycle. The
original comprehensive scripts remain unchanged and use the old transport.
The uploader checks Intel HEX bounds, checksums and replies, and requires the
node-specific build manifest and matching application hash. A manifest is not
proof that the hardware is unique or that the image was physically tested.

Compilation of the prototype explicitly requires
`ANDRUINO_UNSAFE_EXPERIMENTAL_BOOT_BUILD`; the uploader also requires an
explicit unsafe flag. Neither safeguard means the system is ready to flash.
There is no hardware-validated bootloader provisioning procedure. A later
regular-UPDI signature read did reach one ATtiny1614 on 2026-12-26; see the
[reproduction and recovery handoff](ADDRESSABLE_UART_REPRODUCING.md) for its
scope, exact programmer image and remaining blockers.

Software validation so far:

- The portable protocol tests exercise framing, ordering, checksums, bounds,
  failure callbacks, commit and simulated interrupted sessions.
- A host-only integration test transfers an image from the Python uploader to
  the portable C protocol using simulated storage; it does not simulate the
  Nano bridge or target NVM hardware.
- The bridge and seven feature-gated DRV8871 actuator applications compile.
  Their application text sections are linked at the proposed `0x1000` offset.
  The original Node 1 build without the feature flag was compared byte for
  byte with a build from before this change.
- All seven addressed bootloader variants compile within the proposed 4 KiB
  region. Compilation is not evidence that target flash, EEPROM, fuses,
  startup, recovery, shared-bus behavior or physical outputs work correctly.

`tools/build-addressable-uart` is a software-only builder for the seven
bootloader/application pairs and their manifests. It requires the matching AVR
toolchain and megaTinyCore 2.6.11 and will not flash hardware.
`tools/andruino-uart-check` provides an experimental non-actuating addressed
preflight, but has only been exercised with mocks.
`tools/andruino-uart-provision` prepares a regular JTAG2UPDI chip erase,
EEPROM metadata initialization, bootloader write, fuse writes and explicit
read-back verification. It defaults to a software-only preview; its execution
mode requires explicit unsafe and one-factory-fresh-chip/erase confirmations.
It uses 19200 baud, the initial host rate in the strict-source master. This
assumes a compatible master is installed; an AVRDUDE sign-on alone does not
verify that the target is reachable. The image used for the successful
signature read was a distinct variant, as recorded in the handoff above.
It is for one target only and may alter EEPROM. Never use it on a device with
data that must be preserved. The bootloader image must be in shared storage
readable by Android; the temporary EEPROM image is created alongside it and
must also be readable by the app.

The proposed provisioning fuses are `fuse0=0x00` (watchdog disabled),
`fuse1=0xE5` (BOD enabled, nominal 4.2 V), `fuse2=0x01` (16 MHz),
`fuse5=0xC6` (UPDI pin mode), `fuse6=0x04`, `fuse7=0x00`, and
`fuse8=0x10` (proposed 4 KiB boot section). The BOD setting differs from the
existing standard flashing profile. Its tolerance and compatibility with the
actual regulated 5 V supply need review; it does not by itself prove safe
interrupted writes. The datasheet gives BODLEVEL7 a 3.9–4.5 V
[trigger range](https://onlinedocs.microchip.com/oxy/GUID-9175774B-9B45-45D7-A62D-28F07E411073-en-US-4/GUID-86BD7F00-CACB-4F8E-BBF6-E270EE25FDC5.html),
so the actual supply must stay above the maximum trigger level and within
the target's supply and frequency ratings. Fuse operation and NVM behavior
remain target-unverified.

The ATtiny1614 datasheet specifies that [BOOTEND is in 256-byte blocks](https://onlinedocs.microchip.com/oxy/GUID-9175774B-9B45-45D7-A62D-28F07E411073-en-US-4/GUID-B4C7F32B-FEF9-4930-B092-2E702953E23E.html)
and, with APPEND zero, places application code immediately after the boot
section. Its [interrupt controller](https://onlinedocs.microchip.com/oxy/GUID-9175774B-9B45-45D7-A62D-28F07E411073-en-US-4/GUID-12B6A8E2-133D-4877-8958-3B70A91E7256.html)
defaults to the application interrupt table, matching the linked application
at `0x1000`. The [NVM controller](https://onlinedocs.microchip.com/oxy/GUID-9175774B-9B45-45D7-A62D-28F07E411073-en-US-4/GUID-73E7A61B-E4B5-4041-B8E8-7D3B7D9081AC.html)
specifies byte-granular EEPROM erase/write, preserving unmarked bytes in the
same page. These are design checks, not hardware results. The datasheet also
warns that a reset during an NVM write aborts it and that BOD values have
device-specific tolerances.

`tools/andruino-uart-cycle` implements the addressed nine-position cycle with
bounded moves, node-local 100 ms valve pulses, idle/sensor/supply checks,
timeout handling and a best-effort `STOP`. `tools/andruino-uart-suite` checks
selected nodes, optionally uploads matching images, and optionally runs the
cycle. Actuation requires separate explicit unsafe and physical-cutoff/free-
travel confirmations. Both have only been exercised with mocks: a successful
response does not prove a valve physically moved or the circuit is safe.

For software-only preparation, from the repository root in an environment
with Arduino CLI, megaTinyCore 2.6.11 and AVR GCC 7.3.0 installed:

```sh
python3 tools/build-addressable-uart --avr-bin /path/to/avr-gcc/bin \
  --output-dir /path/to/new/output-directory
python3 tools/andruino-uart-provision --node 1 \
  --manifest /path/to/new/output-directory/node-1/manifest.json \
  /path/to/new/output-directory/node-1/bootloader.hex
python3 tools/andruino-uart-upload --help
python3 tools/andruino-uart-suite --help
```

The output directory must not already exist. The provisioner command above is
a preview and does not access hardware. The runtime tools call
`andruino-flash` from `PATH` and require its Android service. Run them with
Python as shown, since shared Android storage may not support executable file
permissions. Build output in private Ubuntu storage must be copied to
Android-readable shared storage before any future provisioning attempt.

Run the portable software tests from the repository root without hardware:

```sh
PYTHONDONTWRITEBYTECODE=1 python3 -m unittest discover -s tests -p 'test_uart_*.py'
test_dir="$(mktemp -d)"
cc -std=c11 -Wall -Wextra -Werror \
  andruino/attiny1614/AddressableBootloader/protocol.c \
  andruino/attiny1614/AddressableBootloader/protocol_test.c \
  -o "$test_dir/protocol-test"
"$test_dir/protocol-test"
c++ -std=c++11 -Wall -Wextra -Werror -I tests/bridge_stubs \
  tests/nano_bridge_sim.cpp -o "$test_dir/bridge-test"
"$test_dir/bridge-test"
c++ -std=c++11 -Wall -Wextra -Werror -Wno-unused-parameter \
  -Wno-deprecated-declarations -I tests/actuator_stubs \
  tests/actuator_pulse_sim.cpp -o "$test_dir/actuator-test"
"$test_dir/actuator-test"
```

The temporary test directory is printed by `printf '%s\n' "$test_dir"` and can
be removed after inspection.

The current uploader starts a new Android serial operation for each 16-byte
chunk. The service waits 2.5 seconds before each operation, so the 8,512-byte
padded actuator image requires at least 22 minutes 10 seconds for chunk
settling alone. A later host OFF command incurs another 2.5-second settle, so
the old host-timed valve test must not be used through this transport. The
experimental application instead implements `VALVE PULSE 100`: it turns the
output off locally before acknowledging. The pulse uses the MCU's blocking
delay and has only been verified with a host simulation, not measured on a
target. The separate UART cycle uses this command.

Before any hardware use, independently review the provisioning, fuse and NVM
design and validate the uploader, boot recovery, electrical bus and actuator
safety. The proposed physical design and remaining ratings are documented in
[seven-node hardware](SEVEN_NODE_UART_HARDWARE.md). Obtain explicit
authorization before performing any hardware test.

## Staged first-node test and recovery plan

This is a test plan, not evidence that the procedure works. Preserve the
archived strict master and the addressed bootloader image and manifest. Confirm
the exact Nano firmware, its host baud, Android-readable image paths and a
regulated 5 V supply; keep load power off. Confirm individual UPDI access is
available for recovery and that no unwanted HV path is active. The successful
signature read established one working communication attempt, not a proven
recovery procedure.

1. With one target, perform a **read-only** signature operation at the
   installed master's correct baud. Stop if the ATtiny1614 signature
   `1e 94 22` is not read. Successful programmer sign-on is insufficient.
2. Only after separately authorizing chip erase, provision its matching
   bootloader and explicitly verify flash, EEPROM metadata and fuses. Stop on
   any error. Verify UPDI access again; do not assume recovery is possible.
3. Use the separate bridge and `python3 tools/andruino-uart-check
   --unsafe-experimental --bootloader 1` to query node 1 without uploading.
   The bootloader remains in its command loop when it answers this query.
   Then upload its matching application with load power off. Check application
   PING, version and LED/blink behavior, then reset and check again.
4. With an independently working UPDI recovery path, deliberately interrupt a
   later UART update and verify that the bootloader stays reachable and a
   complete re-upload works. This is not established by host simulations.
5. Add nodes one at a time; check unique addresses, idle shared-TX levels and
   reset/power sequencing before testing all seven together. Only after
   confirming actual component ratings, cutoff and mechanical travel should
   any motor or valve test be separately authorized.

If provisioning or UART recovery fails, stop and retain the logs. The
intended fallback is individual regular UPDI recovery using the preserved
master and the correct bootloader profile; bootloader recovery is not yet
proven. Do not use the normal
`flash-platform attiny1614` command to preserve an installed bootloader.
