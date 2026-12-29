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

This proves the one-adapter address/preselection architecture for one-node
reflash in a two-node shared-bus test. It does not yet prove three-plus-node
scaling, interrupted-update recovery, or electrical current-load safety.

The next task is Node 2 and the shared-bus test:

1. Provision Node 2 with standard Optiboot over UPDI.
2. Flash Node 2 with the addressed Node 2 application.
3. Connect Node 1 and Node 2 to the same FT232 TXD/RXD and 1 kOhm-protected
   PB3/PB2 nets.
4. Send PING 1 and PING 2 separately.
5. Confirm Node 1 responds only to address 1 and Node 2 only to address 2.
6. Upload to Node 1 and confirm Node 2 continues blinking/responding.
7. Upload to Node 2 and confirm Node 1 continues blinking/responding.
8. Stop on any TX contention or startup response before scaling to more nodes.

UPDI remains individually available for both nodes as recovery.
