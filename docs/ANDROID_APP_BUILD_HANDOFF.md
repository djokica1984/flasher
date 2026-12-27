# Android app build and HV-recovery preparation handoff

This records the Android build and deployment work completed in the Termux/proot session on 2026-12-24. The worktree had pre-existing experimental-HV edits and generated firmware artifacts; none were reset, cleaned, or reverted.

## Build

The first Gradle attempt reached `:app:configureCMakeDebug[arm64-v8a]` and failed because the proot SDK's NDK compiler wrappers resolved back into Termux and could not find `libatomic`, `libunwind`, or the Clang builtins library. It did not stall or run low on memory. For the versionCode 4 build, system Gradle 4.4.1 could not parse the Kotlin project; the app then built successfully with Gradle 8.13, one worker, the existing isolated SDK/NDK/CMake overlays, and Termux ARM64 AAPT2:

```sh
ANDROID_HOME=/root/.local/andruino-android-sdk \
ANDROID_SDK_ROOT=/root/.local/andruino-android-sdk \
ANDROID_NDK_HOME=/root/.local/andruino-android-sdk/ndk/28.2.13676358 \
/root/.local/gradle-8.13/bin/gradle :app:assembleDebug --no-daemon --max-workers=1 \
  -Pandroid.aapt2FromMavenOverride=/data/data/com.termux/files/usr/bin/aapt2
```

Result: `BUILD SUCCESSFUL in 44s`. No Termux crash or hardware operation occurred.

To make the configured toolchain usable without changing Android-wide settings or the SDK package files, the session:

- Installed ARM64 CMake 3.22.1 into `/root/.local/andruino-cmake-3.22.1` inside Ubuntu proot.
- Created an isolated SDK overlay at `/root/.local/andruino-android-sdk`, pointing to the existing Android 35 SDK and NDK 28.2.13676358. Its NDK overlay directs compiler calls to Termux's ARM64 Clang and supplies links to the needed Termux runtime libraries.
- Used Termux ARM64 AAPT2 (`/data/data/com.termux/files/usr/bin/aapt2`), after it successfully compiled the app resources.
- Used an ignored helper at `.gradle/zipalign-wrapper` to run the SDK's x86_64 `zipalign` through QEMU. The Ubuntu proot received the x86_64 glibc packages needed for that tool.

After verifying the compiler link step, one corrected Gradle build completed:

```text
:app:assembleDebug
BUILD SUCCESSFUL in 18s
40 actionable tasks: 10 executed, 30 up-to-date
```

It was invoked with `--no-daemon --max-workers=1`; Gradle still forked a temporary single-use process to honor `org.gradle.jvmargs`, then stopped it at completion. No persistent Gradle process remained.

## Preferred workflow from code-server

Continue using the existing code-server session inside Ubuntu proot; do not
start another Gradle build in parallel or switch back to the system Gradle or
Termux CMake. Before building, perform only lightweight checks:

1. Confirm the repository is the expected workspace and the isolated SDK,
   CMake 3.22.1, NDK overlay, Termux ARM64 AAPT2, and zipalign wrapper from
   the successful build are still available.
2. Confirm `/root/.local/gradle-8.13/bin/gradle` and that
   `gradle.properties` still limits the heap, disables parallel work, and
   allows only one worker. The repository has only a Windows `.bat` wrapper.
3. Run one `:app:assembleDebug` invocation with `--no-daemon
   --max-workers=1`, passing the ARM64 AAPT2 override and the same SDK/tool
   paths used by the successful build.
4. If CMake/NDK reports missing libraries or resolves compiler tools back to
   incompatible Termux paths, stop and repair the isolated toolchain before
   retrying. If Android terminates the process, do not auto-retry: first
   inspect whether Gradle left an APK and whether a build process remains.
5. After success, verify the APK metadata, signature, native libraries, and
   SHA-256 before attempting installation. Do not run hardware commands as
   part of build verification.

The previous build attempts were not all memory failures: the first reached
CMake configuration with an NDK wrapper/runtime mismatch. The later
successful build used the isolated proot toolchain and completed in 18
seconds. Keep the successful toolchain setup and this constrained workflow;
do not raise Gradle memory or worker limits without evidence that the build
itself is failing from an internal Java out-of-memory error.

## Artifact and CLI

- APK: `app/build/outputs/apk/debug/app-debug.apk`
- SHA-256: `19b864ce7fc68f5b36cba84de79ae0ab8c9d20a8d13957b3d7c3874b8647b352`
- APK metadata: `com.example.andruinoflash`, versionCode 4, versionName 0.4.0, compile SDK 35.
- APK verification: valid debug signature; includes `lib/arm64-v8a/libusbexec.so` and `lib/arm64-v8a/libavrdude.so`.
- CLI: `tools/andruino-flash` passes `bash -n`; current source SHA-256 is `f0fdc6bddf84683e89fa4240d512ad9873d0a3acd7766829255afb506ba2e08d`.
- Recovery preflight: the current source CLI requires installed app versionCode 4 or newer. The previously deployed CLI hash was `9caef19397ee225fbfd05d3f65ce146db74f5a21521d8f3cc59524a5e3359e0b`; the v4 guard and explicit recovery erase confirmation have not been deployed to Termux.

## Installation status and safety

VersionCode 4 was installed over versionCode 3 using `adb install -r`; the
upgrade succeeded without uninstalling the app or clearing its data. The user
had previously granted `MANAGE_EXTERNAL_STORAGE` and USB permission to the
USB2.0-Serial adapter. The updated CLI is deployed at the same hash as the
workspace source. The app reports the Nano adapter at
`/dev/bus/usb/001/003`.

The new experimental Nano firmware was flashed to the Nano and all 18,476
programmed bytes were read back and compared against the approved HEX with no
mismatches. Exact `@RECOVERY ARM` and `@RECOVERY DISARM` serial requests both
returned `ERR NODE USES 1 THROUGH 7 CMD=RECOVERY ARG=...`, rather than their
specified acknowledgements. The known `@SWITCH POWER OFF` command returned
`OK POWER OFF D7=1`; it was issued after the ARM test to cancel a possible
one-shot arm and leave target VDD commanded off.

No AVRDUDE device descriptor for the ATtiny1614, HV pulse, target signature
read, chip erase, fuse write, or ATtiny flash write was run. Recovery remains
blocked by the mismatch between the flashed image/source and the observed
RECOVERY command parser response. Target UPDI pulse amplitude and target
voltage have not been measured in this session.

## Additional fail-closed recovery change

The previous service code discarded the Nano replies and proceeded to AVRDUDE
even if setup commands were unacknowledged. VersionCode 4 requires the exact
`OK RECOVERY ARMED D7=0` response before starting AVRDUDE and resets the Nano
if setup fails. However, the flashed Nano returns the generic node-parser
error for this command despite verified flash readback, so the handshake
cannot pass and the app will fail closed before sending an ATtiny descriptor.
Diagnose the running firmware's command-dispatch behavior before any target
operation.

The versionCode 4 APK is installed and verifies with SHA-256
`19b864ce7fc68f5b36cba84de79ae0ab8c9d20a8d13957b3d7c3874b8647b352`. The
recovery CLI source is deployed at SHA-256
`f0fdc6bddf84683e89fa4240d512ad9873d0a3acd7766829255afb506ba2e08d`.

The previous Nano master image was rebuilt with its hash-enforcing builder
into a temporary output without flashing hardware and matched the pinned
`e110daae55b9514ffad027845499acdef9f99955a16abacc36b030939203cd6e`. The
updated recovery image separately reproduces
`738c981078ece638037e982f693cf79d07ec3fe286d5a654669ae7904f264adc`. Neither
was flashed during this task. The untracked Arduino-CLI-generated HEX in the
source directory has a different hash and was not used as proof.

## Descriptor-triggered HV recovery workflow (2026-12-26)

Update: The original pinned Nano image in this section exceeded the
ATmega328P's static RAM. A corrected image and the subsequent integrated attempt
are recorded in [EXTERNAL_HV_UPDI_EXPERIMENTAL.md](./EXTERNAL_HV_UPDI_EXPERIMENTAL.md#ram-fix-and-integrated-attempt-2026-12-26).
That attempt reached descriptor processing but did not flash the target.

The experimental flow now arms HV with `@HV_ARM`, starts the same bundled
AVRDUDE/JTAG2UPDI path, and waits for AVRDUDE's ATtiny1614 device descriptor.
The Nano then power-cycles target VDD, waits 65 ms, applies the external pulse
and UPDI-enable timing, and immediately continues with the existing descriptor
handler's double-BREAK and target initialization. The older pre-sign-on
`@HV_RECOVER` operation is rejected. Android app versionCode 8 is required.
The matching Nano source image SHA-256 is
`907436cabdcd45f113eda5203d2abfda5315f0dd7bf67d6ad828ccb6bc7d0bd6`.

This workflow has been source-edited but not hardware-tested. The pulse
amplitude/timing at the target remains unverified, and no target signature or
flash verification has been obtained.

The Nano builder reproduced the pinned image hash. The versionCode 7 APK was
packaged and installed, but the Termux CLI could not verify it using its
package-list query. VersionCode 8 adds a read-only app-version service action,
and the CLI now uses that action to fail closed if the installed app is too old
or does not support the probe. The versionCode 8 APK SHA-256 is
`ae4667f749117756dffb5d87ac94b3ffba6baa4133723098d2e5f87f00e63dd7`.
Package metadata and signature were verified, versionCode 8 was installed,
and a direct service probe returned `APP_VERSION_CODE 8`.

CMake still loops during NDK compiler identification because its `clang`
symlink invokes the Termux wrapper recursively. The APK package reuses the
existing CMake JNI output; the native bridge sources are unchanged. No HV pulse
or ATtiny flash was attempted. The user reports a 12 V target-side scope
reading but cannot measure pulse width; firmware requests a 700 us pulse. The
updated CLI source hash is
`b75caf27d3f5ab9b4a1cce8ae46cdd38203f80c6c3e638acca9da930b87aefd8`. Copy
`tools/andruino-flash` to `~/bin/andruino-flash` in Termux before the recovery
command; the earlier CLI version check is not compatible with this device's
package-query behavior.
