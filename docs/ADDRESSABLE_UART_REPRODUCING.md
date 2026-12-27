# Addressed UART: reproduction and recovery handoff

Status recorded 2026-12-26 UTC. This is an **experimental, not yet
hardware-validated** bootloader and two-wire upload workflow. It is not a
claim that the seven-node system is ready for production or safe to actuate.
This document records what was done and a gated procedure for future work; it
does not authorize a new flash, a physical wiring change, or actuator motion.
No HV operation is part of the planned workflow.

## What is established

- Seven addressed ATtiny1614 bootloader/application pairs and the Nano bridge
  compiled. The builder checks image ranges, and the portable protocol,
  bridge, actuator and Python workflow tests passed on host simulations. The
  latest Python run had 22 tests. These results do not simulate target NVM or
  establish shared-wire electrical safety.
- At about 21:45 UTC on 2026-12-26, one **regular, non-HV, read-only** UPDI
  operation at 19200 baud returned the actual target signature
  `1e 94 22` and `RESULT success`. The app attempted bus restoration and
  reported `ERR NO RESPONSE FROM NODE 6`; this is separate from the successful
  direct signature read. The operation reset the Nano afterward. The log is
  `/storage/emulated/0/Download/AndruinoFlash/cli-1798321516-5232-28267.log`,
  SHA-256 `5cf3f8c17ae892527b77d2a3e5eebb739d0e9cc644964007f7c8d90e0e03ec37`.
  The USB path at that moment was `/dev/bus/usb/001/034`; it is not stable.
- Earlier target initialization failures, including the separate
  `cli-agent-retry-1k-hvflash-1.log` HV attempt, did not show a target
  signature or a successful write. The later success does not explain those
  failures or prove all seven chips work.
- No addressed bootloader has been installed or tested on an ATtiny1614 in
  this workflow. UART uploads, interrupted-update recovery, simultaneous
  seven-node behavior, and motor/valve safety remain unverified.

## Preserve the exact starting point

The Git HEAD was `403c136323a1e7b3fdbfc0d2d1ed9820b0b5e386`, but the
addressed-bootloader work and other changes were **uncommitted**, including
untracked files. A clean checkout of that commit alone is not a reproduction.
Preserve the complete current workspace, including untracked files, before
resetting, cleaning, replacing or recloning anything. Save a separate copy of
the build manifests, generated images, relevant logs, and this document.
Keep backups private and inspect their contents for secrets before sharing.
Creating this handoff did not itself create or verify an archive.

For example, from Termux, after verifying the source and destination paths
and ensuring the archive does not already exist:

```sh
cd /storage/emulated/0/Download
tar --exclude='flasher/.git' -czf andruino-source-snapshot-20261226.tar.gz flasher
sha256sum andruino-source-snapshot-20261226.tar.gz
```

This example saves files including untracked files but omits Git history;
also record `git rev-parse HEAD`, `git status --short`, and the repository
remote separately. Store the archive away from the only copy of the workspace.
To restore, extract into a **new empty directory**, inspect it, and compare
hashes; do not extract over an existing working tree. The snapshot can be
large because it includes generated files. Do not run broad cleanup commands.

Important inputs include:

| Purpose | Repository path |
|---|---|
| Bootloader runtime and protocol | [`andruino/attiny1614/AddressableBootloader/`](../andruino/attiny1614/AddressableBootloader/) |
| Seven-address actuator application | [`DRV8871AS5600Node1.ino`](../andruino/attiny1614/DRV8871AS5600Node1/DRV8871AS5600Node1.ino) |
| Optional feature-gated BlinkNode library | [`attiny_bus_node.h`](../andruino/attiny1614/libraries/AndruinoBusNode/src/attiny_bus_node.h) |
| Nano bridge | [`ExperimentalTwoWireBridge.ino`](../andruino/nano/ExperimentalTwoWireBridge/ExperimentalTwoWireBridge.ino) |
| Builder and provisioner | [`build-addressable-uart`](../tools/build-addressable-uart), [`andruino-uart-provision`](../tools/andruino-uart-provision) |
| UART tools | [`andruino-uart-upload`](../tools/andruino-uart-upload), [`andruino-uart-check`](../tools/andruino-uart-check), [`andruino-uart-suite`](../tools/andruino-uart-suite), [`andruino-uart-cycle`](../tools/andruino-uart-cycle) |
| Offline tests | [`tests/`](../tests/) |
| Hardware and protocol details | [hardware proposal](SEVEN_NODE_UART_HARDWARE.md), [prototype design](ADDRESSABLE_UART_BOOT_EXPERIMENT.md) |

## Distinguish the Nano images

The successful signature log followed an earlier Nano write and read-back
of a **single-node-mask strict-source variant**, recorded in
`/storage/emulated/0/Download/AndruinoFlash/cli-agent-nano-strict-install-20261226.log`.
The written image is
`/storage/emulated/0/Download/AndruinoFlash/cli-agent-strict-master-20261226.hex`,
SHA-256 `3bddff4fe753bf92e351282fb8fe86eb13e6ecbdaec13fb0812f5fa9506f8a86`.
That record is evidence of the image written then, not proof of what is
installed after any subsequent operation.

It is **not** the archived original
[`uno-jtag2updi-strict.hex`](../releases/uno-jtag2updi/uno-jtag2updi-strict.hex),
SHA-256 `19889521fed85125927b623edbc3c55cfa6fcca74e4fa6aed625c4088e9a9c5d`.
The variant, source reconstruction and hash-checked build are described in
[the existing reproduction guide](REPRODUCING.md). Preserve both exact
images; do not replace the archive or treat a same-named build as identical.

The previous Nano read-back
`/storage/emulated/0/Download/AndruinoFlash/cli-agent-nano-backup-20261226.hex`
has SHA-256 `2c32b0a1564ed58ee3dd455cec6058a6549a8651dbd23ac6bcb04fe47d18c7fa`.
It is a **full 32 KiB read**, including bootloader region; do not blindly
flash it back using the normal Nano application upload procedure. Its origin
and restore method require separate review.

The two-wire bridge is a **different Nano firmware**. Switching to it
replaces the running JTAG2UPDI application. Before doing so, preserve and
verify the exact master image and establish a separate, authorized Nano
restore method. The tested Nano profile uses the old 57600-baud ATmega328P
bootloader; confirm the actual Nano before any upload. Restoring a master
does not itself restore a failed ATtiny bootloader.

## Toolchain and software-only rebuild

The recorded environment used Android app `com.example.andruinoflash`
versionCode 8 / versionName 0.8.0, Arduino CLI 1.2.2, Arduino AVR core
1.8.8, megaTinyCore 2.6.11 and AVR GCC
`7.3.0-atmel3.6.1-azduino7b1`. The recorded AVR tool directory was
`/root/.arduino15/packages/DxCore/tools/avr-gcc/7.3.0-atmel3.6.1-azduino7b1/bin`
inside Ubuntu proot. Termux needs Python 3 and the `andruino-flash` command;
the Android app owns USB permission and the serial connection. For a fresh
Android/Termux/proot installation and the separate strict-master build, use
[the general setup](REPRODUCING.md); Android app build specifics are in
[the Android build handoff](ANDROID_APP_BUILD_HANDOFF.md).

The installed Termux CLI and workspace CLI were not identical: their
SHA-256 values were respectively
`b75caf27d3f5ab9b4a1cce8ae46cdd38203f80c6c3e638acca9da930b87aefd8` and
`57e1b553e05f00c211688e0226c49669d285785d2985276e1ea2e064cb900fa6`.
The observed difference was an experimental-HV image hash; do not assume
future copies remain equivalent. Do not overwrite an installed CLI without
first preserving and comparing it. The successful signature used the
installed CLI. The Android app's installed APK hash was not established.

From the preserved workspace inside Ubuntu proot, with the toolchain
available, this builds but does **not** flash. The output path must not exist:

```sh
cd /storage/emulated/0/Download/flasher
arduino-cli version
arduino-cli core list
python3 tools/build-addressable-uart \
  --avr-bin /root/.arduino15/packages/DxCore/tools/avr-gcc/7.3.0-atmel3.6.1-azduino7b1/bin \
  --output-dir /storage/emulated/0/Download/andruino-uart-build-20261226
arduino-cli compile --fqbn arduino:avr:nano:cpu=atmega328old \
  --output-dir /storage/emulated/0/Download/andruino-uart-bridge-20261226 \
  andruino/nano/ExperimentalTwoWireBridge
```

If these paths, versions or source files differ, resolve the difference rather
than silently substituting a toolchain. The builder creates `node-1` through
`node-7`, each with `bootloader.hex`, `application.hex`, and `manifest.json`.
It compiles temporary sketch copies, enforces the boot/application regions,
and records node, source and image hashes. Output must be readable by the
Android app for future programming. Manifests do not prove physical identity.

Reference SHA-256 values of the last software build; differences require
investigation rather than automatic acceptance:

| Node | bootloader.hex | application.hex |
|---|---|---|
| 1 | `422cd3bef62e92a99032e537bcce4f2ad28ea8c27140143940935aace239e9ee` | `b783d18daffc0d61b54717bb2efdd70978cf16264db05b60205f104f6913a728` |
| 2 | `14d691bd3a5d5cff58decff39216753182cdd7c864fb676f159b059c7a1c27f4` | `7d3c1e7e9356ec98e39c264d6a7f932d3500be009a8027e97895f74d4c0f4871` |
| 3 | `1f2b589337cdeec41854f017faa0c00658e9f2764a4c828123c519a66936a497` | `629ce4b9bd5778f406ee24e909f4c82f45ff381d38d62f6f3e69d0a6488e7449` |
| 4 | `a76ad38449d7f96aa270623920900462653c4689ffe0f45e0d1acec994cf6ce4` | `191e88f6b9a24dd4b71f8f8ae36314211d9a5f16f66ecc631aa994c00df24888` |
| 5 | `430ae87cc5347cc191bb0eaf0af7a0ae86c50ed499556178bebedfc5d23d7cc4` | `8bcd0662766723d113d9dde1f295a71f468b634ce0964d2d191a67ca3ee8ea6f` |
| 6 | `5d12875d61f5cd12b4624458d56bb915517587a73f6ff8af387f3373015152fd` | `f5af39073fd788514d3f131eebfefae128e2f25e90ca5dba2ffa6e13a6e2574f` |
| 7 | `10736a18014f50cbeb49822164870a449bfef47904cd5b0d43b8fa305d12d9bc` | `1eb095b6ebcbbc698688eb3ed96fe29e8a16fa4d051f09d1c40d492fde51be27` |

The corresponding bridge HEX SHA-256 was
`ebd8a2cbd068c6dcae43457cdc4d94baf33ca78270449ea9b3689558df5a5395`.
The bridge source SHA-256 was
`2545538e2272585dc6361e50c3d014b927b4a2842a58db90d1f40802340fb95a`.
These identify unverified build artifacts, not approved production images.
The reviewed pairs and manifests currently reside in the temporary session
directory
`/root/.copilot/session-state/ec9a2fe5-fa97-401a-93f3-90699b8f4687/files/addressable-system-build-reviewed/`;
the bridge is
`/root/.copilot/session-state/ec9a2fe5-fa97-401a-93f3-90699b8f4687/files/nano-two-wire-reviewed/ExperimentalTwoWireBridge.ino.hex`.
These locations are not durable releases and are not directly readable by
the Android app. Preserve copies and verify their hashes from an environment
with access before the session storage disappears. Also preserve the external
logs and Nano images above separately; the workspace archive does not contain
them.

For example, after rebuilding, compare the actual files with the table and
their matching manifests:

```sh
sha256sum /storage/emulated/0/Download/andruino-uart-build-20261226/node-{1,2,3,4,5,6,7}/bootloader.hex
sha256sum /storage/emulated/0/Download/andruino-uart-build-20261226/node-{1,2,3,4,5,6,7}/application.hex
sha256sum /storage/emulated/0/Download/andruino-uart-bridge-20261226/ExperimentalTwoWireBridge.ino.hex
```

These brace-expansion examples assume Bash. Compare all values rather than
only checking that the command runs.
Run the host-only test commands in [prototype validation](ADDRESSABLE_UART_BOOT_EXPERIMENT.md)
before any future hardware steps.

## Layout and safety boundaries

The proposal reserves flash `0x0000..0x0fff` for the bootloader and
`0x1000..0x3fff` for an application. EEPROM bytes 240–247 hold update
metadata/request; initial metadata is explicitly written and verified.
The experimental provisioner writes `fuse0=00`, `fuse1=E5`, `fuse2=01`,
`fuse5=C6`, `fuse6=04`, `fuse7=00`, and `fuse8=10`. It uses ordinary
JTAG2UPDI at 19200 baud and a **chip erase**. BOD level 7 is nominally 4.2 V
with a specified 3.9–4.5 V trigger range; confirm supply, target ratings and
voltage margin. EEPROM erase/preservation depends on prior fuse state, and
metadata initialization modifies EEPROM. The provisioner is explicitly
restricted to one factory-fresh target and does not preserve prior contents.
These operations are not yet hardware-verified.

Ordinary `andruino-flash flash-platform attiny1614` uses chip erase and
writes `fuse8=00`; it can destroy or disable this bootloader. Do not use it
as an update method for provisioned nodes. Never use `-F` to bypass a bad
signature or activate the experimental HV path as an implicit fallback.

The intended Nano-to-node wiring, seven-node TX high-impedance requirement,
individual sensor and motor/valve wiring, component ratings, and power cutoff
are described in the [hardware proposal](SEVEN_NODE_UART_HARDWARE.md). It
does not assert the current breadboard wiring. A serial `STOP` and the
blocking local 100 ms pulse are not an emergency stop; output safety requires
appropriate hardware pulls, rated protection, and an independent cutoff.

## Next steps, gated

These are **future** examples, not commands run by creating this document.
Before any chip erase, firmware upload, rewiring or actuation, review the
actual setup and obtain explicit authorization. Use one target and keep
motor/valve load power off for the first programming tests. Preserve logs and
the exact images/manifests for each attempted step. Run runtime commands in
Termux, where `andruino-flash` is available; the Ubuntu proot is for the
build. Shell variables do not carry between separate shells. Independently
review the fuse/NVM design and electrical and actuator safety before starting;
compilation and these examples do not establish readiness for flashing.

1. Confirm which Nano firmware is installed, that its recovery image is
   preserved, that only the intended target is present, and that 5 V and
   grounds are compatible. Discover the current path with
   `andruino-flash devices`; do not reuse `/dev/bus/usb/001/034` by assumption.
   The following is the successful operation's form, using the newly
   discovered path. It reads target memory but the service may issue bus
   restore commands and reset the Nano:

   ```sh
   USB=/dev/bus/usb/BBB/DDD  # replace with the current path
   andruino-flash run --usb-device "$USB" -- \
     -v -v -c jtag2updi -b 19200 -p t1614 -U signature:r:-:h
   ```

   Require actual `1e 94 22` and terminal `RESULT success`. A programmer
   sign-on, printed AVR part description, or a stale log is not enough.
2. Before chip erase, preview node 1's provisioning command:

   ```sh
   cd /storage/emulated/0/Download/flasher
   BUILD=/storage/emulated/0/Download/andruino-uart-build-20261226
   python3 tools/andruino-uart-provision --node 1 --usb-device "$USB" \
     --manifest "$BUILD/node-1/manifest.json" "$BUILD/node-1/bootloader.hex"
   ```

   This is **preview only**. After separate approval for one factory-fresh
   chip and destructive erase, the same command requires both
   `--execute-unsafe` and `--confirm-one-factory-fresh-chip-and-erase`.
   It then writes and verifies metadata, bootloader and the specified fuses.
   Stop on any error or missing verification; do not assume partial writes
   are recoverable.
3. Before replacing the Nano master, verify that a known-good master image
   and restoration method are available. After separately authorizing and
   installing the experimental bridge, use its 19200-baud host / 2400-baud
   node link to query the fresh bootloader. Run `andruino-flash devices`
   again and update `USB` if the path changed:

   ```sh
   python3 tools/andruino-uart-check --unsafe-experimental --bootloader \
     --usb-device "$USB" 1
   ```

   Expect `B1 OK I I` for an invalid/no application, or `B1 OK I V` for a
   valid application. The query keeps an answering bootloader in its command
   loop. It is not a proof of unique addressing or electrical safety.
4. After a separate authorization for a UART application write, use the
   matching node-specific manifest and image:

   ```sh
   python3 tools/andruino-uart-upload --unsafe-experimental --node 1 \
     --usb-device "$USB" --manifest "$BUILD/node-1/manifest.json" \
     "$BUILD/node-1/application.hex"
   ```

   At least 22 minutes 10 seconds are required for per-chunk settling alone
   for the recorded 8,512-byte padded image. Check PING, VERSION and LED
   behavior with load power off. `andruino-uart-check` without `--bootloader`
   additionally requires a working AS5600 and idle outputs; absence of a
   sensor causes it to fail. The `suite` may optionally upload images and
   may actuate only with its separate flags; read its `--help` and inspect
   the applicable code before use.
5. Once individual regular-UPDI recovery is demonstrably available, test
   interrupted-update behavior and re-upload on one node. Then provision
   other addresses individually, preserving matched manifests; after each
   first-node UART trial the Nano must be returned to the master firmware
   before another UPDI provisioning operation. Validate shared TX release,
   addressing and power sequencing incrementally before testing all seven.
   Confirm load ratings and physical cutoff before any separately authorized
   motor or valve cycle. Provisioning all seven individually before switching
   the Nano to the bridge is also the intended eventual assembly workflow,
   but would commit all seven to the unproven bootloader before the first
   UART trial; make that decision only after reviewing the pilot results.

## If something fails

- **Signature or initialization fails:** stop; record the exact response and
  current device path. Check measured target supply and the actual intended
  UPDI path without assuming historical wiring. `RSP_NO_TARGET_POWER` is a
  programmer response, not an independent VDD measurement. Do not erase,
  force the signature, or assume another chip has the same fault.
- **Provisioning or verification fails:** retain the log, image and manifest.
  Treat flash, EEPROM and fuse state as unknown. Do not repeat an erase
  blindly. A separately verified normal-UPDI procedure and the matching image
  are the intended recovery route; they have not yet been proven for this
  bootloader.
- **UART transfer or acknowledgement fails:** outputs should be physically
  safe; retain the logs. The uploader does not retry individual lost
  acknowledgements; after diagnosis, a full upload must start from the
  beginning. Staying in the bootloader after interruption is a design goal,
  not a demonstrated property. If bootloader communication is lost, stop
  and assess individual UPDI recovery.
- **Shared bus or actuator behavior is unexpected:** stop the test and use
  the independent load-power cutoff if needed. A software status response
  does not establish that a valve moved or that every other node released TX.
