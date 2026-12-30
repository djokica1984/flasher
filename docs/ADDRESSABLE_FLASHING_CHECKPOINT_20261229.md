# Addressable flashing checkpoint - 2026-12-29

This checkpoint records the implementation and hardware work performed for
addressable ATtiny1614 flashing using a single FT232/V1350 USB-to-TTL adapter.

## Verified result for Node 1

Node 1 passed the standard-megaTinyCore-Optiboot address/preselection gate:

- Optiboot was written through UPDI and read back.
- The addressed BlinkNode1 application was uploaded over UART.
- 7026 application bytes were written and verified.
- `ping 1` returned `NODE 1 PONG`.
- `status 1` returned `NODE 1 STATUS COMM V=OFF M=OFF L=ON U=ON`.
- `boot 1` returned `NODE 1 BOOT READY`.
- AVRDUDE at 115200 baud rewrote the same application and verified 7026 bytes.
- A second `ping 1` returned `NODE 1 PONG`, proving application restart.

This verifies Node 1 application selection and Optiboot reflash behavior.
It does not verify address filtering inside Optiboot or shared-TX behavior
with Node 2 or additional nodes.

## Architecture

The recommended architecture uses standard Optiboot as the bootloader and
application firmware for address selection:

1. Nodes run application firmware at address 1, 2, and later 3-7.
2. Node applications receive addressed text commands at 2400 baud.
3. Only the matching node acknowledges PING/STATUS/BOOT.
4. The selected node writes boot-request EEPROM state and software-resets.
5. Standard Optiboot starts on the selected node.
6. The Windows utility closes 2400-baud COM access and opens 115200-baud
   AVRDUDE STK500v1 access.
7. AVRDUDE writes and verifies only the selected node.
8. The selected node restarts and PING becomes available again.

Optiboot itself remains unchanged. Address selection is implemented in
the application and Windows utility.

## Implemented files

- [`attiny1614-addressed-optiboot.py`](../tools/attiny1614-addressed-optiboot.py)
  Windows COM utility for PING, STATUS, BOOT, and AVRDUDE upload.
- [`build-attiny1614-addressed-optiboot.ps1`](../tools/build-attiny1614-addressed-optiboot.ps1)
  Builds Node 1 or Node 2 BlinkNode applications with address BOOT support.
- [`test-attiny1614-addressed-node1.ps1`](../tools/test-attiny1614-addressed-node1.ps1)
  Stage-oriented Node 1 compile, Optiboot provision, UART install, PING,
  and reflash wrapper.
- [`test_addressed_optiboot_cli.py`](../tests/test_addressed_optiboot_cli.py)
  Intel HEX and PING/AVRDUDE profile tests.
- [`ATTINY1614_TWO_NODE_UART_POC.md`](ATTINY1614_TWO_NODE_UART_POC.md)
  Wiring, current status, attempted POC details, and staged test sequence.

The addressed application behavior remains in
[`attiny_bus_node.h`](../andruino/attiny1614/libraries/AndruinoBusNode/src/attiny_bus_node.h).

## Custom-bootloader tryouts

The repository also contains experimental custom bootloader tools, but they
are not the active architecture:

- `andruino/attiny1614/AddressableBootloader/`
- `tools/build-attiny1614-uart-poc.py`
- `tools/attiny1614-uart-poc.py`
- `tools/attiny1614-uart-poc-provision.ps1`
- `tools/merge-attiny1614-hex.py`
- `tools/compare-attiny1614-hex.py`

The custom tryouts established:

- Both node 1 and node 2 application pairs could be built.
- Independent UPDI read-back could verify the custom combined HEX.
- UART startup did not return a reliable valid protocol response.
- Several clock, baud-register, PB2, and TX-state variants were tried.
- Standard Optiboot successfully proved 115200 UART TX/RX and flash verification
  on Node 1.

The custom implementation is therefore not a hardware-validated alternative
and must not be substituted for standard Optiboot in the next test.

## One-node wiring used successfully

UPDI provisioning:

| FT232 | ATtiny1614 |
|---|---|
| TXD | 4.7 kOhm -> PA0/UPDI, pin 10 |
| RXD | PA0/UPDI, pin 10 |
| VCC | VDD, pin 1 |
| GND | GND, pin 14 |

UART application and Optiboot:

| FT232 | ATtiny1614 |
|---|---|
| TXD | PB3/RX, physical pin 6 |
| RXD | PB2/TX, physical pin 7 |
| VCC | VDD, physical pin 1 |
| GND | GND, physical pin 14 |

No UPDI and UART wires should be left on PA0/PB2/PB3 simultaneously.

## Next checkpoint

### 2026-12-29 Node 2 and shared-bus verification

- Node 2 standard megaTinyCore Optiboot was identified, written, verified, and
  restored by UPDI.
- Node 2 address 2 BlinkNode application was uploaded over UART and verified:
  7026 bytes written and read back.
- Node 2 isolation PING returned `NODE 2 PONG`.
- Both nodes were connected to the same FT232 TXD/PB3-RX and RXD/PB2-TX bus.
- Node 1 PING returned `NODE 1 PONG`.
- Node 2 PING returned `NODE 2 PONG`.
- Node 1 STATUS returned `NODE 1 STATUS COMM V=OFF M=OFF L=OFF U=ON`.
- Node 2 STATUS returned `NODE 2 STATUS COMM V=OFF M=OFF L=OFF U=ON`.
- Addressed `1 BOOT` entered Optiboot and AVRDUDE rewrote Node 1.
- Node 1 7026-byte application write and read-back verification passed.
- After the Optiboot timeout, Node 1 PING returned `NODE 1 PONG`.
- Node 2 PING remained responsive after Node 1 was reflashed.
- Node 1 and Node 2 STATUS remained responsive after the reflash.

### 2026-12-29 fresh Node 1/Node 2 start

- Replacement Node 1 identified as `1E9422` and was written standard
  Optiboot plus the address 1 application.
- Node 2 identified as `1E9422` after pin14/GND was restored, and was written
  standard Optiboot plus the address 2 application.
- Both Node 1 and Node 2 PING passed on the shared PB3/PB2 bus.
- Node 1 STATUS returned `NODE 1 STATUS COMM V=OFF M=OFF L=ON U=ON`.
- Node 2 STATUS returned `NODE 2 STATUS COMM V=OFF M=OFF L=ON U=ON`.
- The current two-node state is ready for individual BOOT/reflash testing.

This proves the one-adapter address/preselection architecture for one-node
reflash in a two-node shared-bus test. It does not yet prove three-plus-node
scaling, interrupted-update recovery, or electrical current-load safety.

### 2026-12-29 final day findings

- Node 2 initially failed UPDI because its GND/pin14 connection was missing.
  After pin14 was connected, Node 2 identified as `1E9422`, had fuses
  fuse0=`00`, fuse1=`00`, fuse2=`02`, fuse5=`C5`, fuse6=`04`,
  fuse7=`00`, and fuse8=`02`, and standard Optiboot was written and read-back
  verified.
- Node 2 address 2 BlinkNode application was uploaded over UART and verified:
  7026 bytes written and read back.
- The PA4/PA5/PA6/PA7 200 ms pulse sketch was added and compiled.
- The PA4-PA7 application was uploaded through Optiboot and verified:
  1494 bytes written and 1494 bytes read back and verified.
- The PA4-PA7 upload exposed a manual reset-timing requirement. The successful
  repeat used a power-cycle before launch and another power-cycle after
  AVRDUDE entered synchronization/retry behavior.
- The addressable two-node utility should therefore wait for an explicit
  reset/power-cycle confirmation before opening AVRDUDE.
- The root two-node implementation remains host-side preselection plus
  standard Optiboot STK500v1; no custom addressable bootloader is required
  for the verified Node 1/Node 2 path.

### 2026-12-30 four-node Node 4 shared-bus reflash

- Node 4 standard Optiboot was identified and read-back verified.
- Address 4 BlinkNode application was provisioned and isolated PING/STATUS
  passed before the full shared-bus test.
- Address 4 BOOT was sent from the existing shared FT232 RX/TX bus.
- AVRDUDE rewrote 7026 bytes and read them back twice, with all verification
  passing.
- After the Optiboot timeout, Nodes 1, 2, and 3 still PONGed.
- Node 4 sent `�ODE 4 PONG`: the address and remainder of the line were intact,
  but the first `N` character was corrupted.
- This proves Node 4 can be addressed, entered Optiboot, reflashed, and
  restarted. A Node 4 first-byte UART startup issue remains to be isolated.

### 2026-12-29 Node 1/Node 2 PA5 speed variants

- Node 1 was compiled with `NODE_BLINK_INTERVAL_MS=500`.
- Node 2 was compiled with `NODE_BLINK_INTERVAL_MS=333`.
- Both applications were reflashed through the existing shared FT232 RX/TX bus
  without UPDI or PB2/PB3 rewiring.
- The utility independently set and confirmed:
  - `NODE 1 BLINK 500`
  - `NODE 2 BLINK 333`
- Node 1 PA5 therefore toggles every 500 ms.
- Node 2 PA5 therefore toggles every 333 ms.
- Relative to 1000 ms behavior, Node 1 is approximately 2x faster and Node 2
  is approximately 3x faster.

### 2026-12-29 swapped Node 1/Node 2 PA5 speeds

- Node 1 retained address 1 and switched to 333 ms PA5 toggling.
- Node 2 retained address 2 and switched to 500 ms PA5 toggling.
- Both swapped variants were compiled and flashed through the shared
  FT232 RX/TX bus without UPDI or PB2/PB3 rewiring.
- Node 1 application write/read-back verified with 7026 bytes.
- Node 2 application write/read-back verified with 7026 bytes.
- The runtime `BLINK 333` command returned `NODE 1 BLINK 333`.
- The runtime `BLINK 500` command returned `NODE 2 BLINK 500`.
- Final PING checks returned `NODE 1 PONG` and `NODE 2 PONG`.

This proves address identity remains attached to each node while application
behavior can be changed independently during shared-bus reflashing.

### 2026-12-30 Node 3 and Node 4 isolated verification

- Node 3 was identified as `1E9422`, had Optiboot written and verified, and
  its address 3 BlinkNode application was uploaded and verified with 7026 bytes.
- Node 3 isolated PING returned `NODE 3 PONG`.
- Node 4 was identified as `1E9422`, had Optiboot written and verified, and
  its address 4 BlinkNode application was uploaded and verified with 7026 bytes.
- Node 4 isolated PING returned `NODE 4 PONG`.
- Node 4 STATUS returned `NODE 4 STATUS COMM V=OFF M=OFF L=ON U=ON`.
- Nodes 1-4 now have separate address-specific application builds.
- A shared four-node PING/STATUS/reflash test remains the next hardware gate.

### 2026-12-30 four-node comprehensive preflight

The new Windows runner
[`comprehensive-addressable-node1-4.ps1`](../tools/comprehensive-addressable-node1-4.ps1)
builds fresh address-specific BlinkNode applications for Nodes1-4, preflights
PING/STATUS, reflashes each address sequentially, sets BLINK 200, and repeats
PING/STATUS.

The first authorized run stopped safely before any Node reflash:

- Node 1 PING/STATUS passed.
- Node 2 PING/STATUS passed.
- Node 3 PING/STATUS passed.
- Node 4 PING returned `�ODE 4 PONG`, instead of exact `NODE 4 PONG`.

No reflash occurred in that run. Do not retry Node4 writes until its
PB2/PB3 TX line, 1 kΩ resistor, and startup timing pass isolated PING.

The next task is to scale the already verified two-node architecture:

1. Preserve the exact Node 1 and Node 2 application/Optiboot images.
2. Add Node 3 through Node 7 addresses and application manifests.
3. Confirm each node PING/STATUS address independently.
4. Upload to Node 1 and verify the other nodes continue.
5. Repeat for Node 2, then Node 3 onward.
6. Stop on TX contention or reset-window disagreement.
7. Do not scale beyond the two-node proof until three-node isolation passes.

UPDI remains individually available for both nodes as recovery.

### 2026-12-30 seven-node PING verification

- Node 5 identified as `1E9422`, was written standard Optiboot, and its address
  5 BlinkNode application was uploaded and verified with 7026 bytes.
- Node 6 identified as `1E9422`, was written standard Optiboot, and its address
  6 BlinkNode application was uploaded and verified with 7026 bytes.
- Node 7 identified as `1E9422`, was written standard Optiboot, and its address
  7 BlinkNode application was uploaded and verified with 7026 bytes.
- All seven address-specific BlinkNode applications passed isolated PING/
  STATUS checks or isolation setup.
- With Nodes1-7 connected to the same FT232 PB3/PB2 bus, PING 1 through PING 7
  all returned the exact matching `NODE N PONG` response.
- No UPDI wire or PB2/PB3 rewire was used for the seven-node PING test.

### 2026-12-30 comprehensive runner gate

A four-node shared-bus comprehensive runner was added:

- [`comprehensive-addressable-node1-4.ps1`](../tools/comprehensive-addressable-node1-4.ps1)

It builds fresh address-specific Node1-4 BlinkNode applications, PING/STATUS
preflights all nodes, then flashes Nodes1-4 sequentially and rechecks PING/
STATUS.

The authorized preflight run stopped before any reflash:

- Node 1 PING/STATUS passed.
- Node 2 PING/STATUS passed.
- Node 3 PING/STATUS passed.
- Node 4 PING returned `�ODE 4 PONG`; the remaining line was intact.

No write occurred in that run. Node4 first-byte corruption must be isolated
before another BOOT/reflash sequence. Node1-3 keep their verified applications.
