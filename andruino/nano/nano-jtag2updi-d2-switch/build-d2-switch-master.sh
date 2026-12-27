#!/usr/bin/env bash
set -euo pipefail

source_dir="${1:?Usage: build-strict-master.sh SOURCE_DIR OUTPUT_HEX}"
output_hex="${2:?Usage: build-strict-master.sh SOURCE_DIR OUTPUT_HEX}"
expected_sha256="b916f814417d81d4d6ada259080eb92dd4a88dafdc6039046c9723d634ef14a4"

for source in "$source_dir/jtag2updi.ino" "$source_dir/jtag2updi.cpp"; do
    if [[ ! -f "$source" ]]; then
        echo "Missing D2-switch master source file: $source" >&2
        exit 1
    fi
done

arduino_root="${ARDUINO15_DIR:-$HOME/.arduino15}"
core="$arduino_root/packages/arduino/hardware/avr/1.8.8"
tool="$arduino_root/packages/arduino/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7"
gcc="$tool/bin/avr-gcc"
gxx="$tool/bin/avr-g++"
objcopy="$tool/bin/avr-objcopy"

for path in "$core/cores/arduino/Arduino.h" "$gcc" "$gxx" "$objcopy"; do
    if [[ ! -f "$path" ]]; then
        echo "Missing D2-switch build dependency: $path" >&2
        exit 1
    fi
done

output_dir="$(dirname -- "$output_hex")"
mkdir -p -- "$output_dir"
build_dir="$(mktemp -d "$output_dir/.strict-master-build.XXXXXX")"
trap 'rm -rf -- "$build_dir"' EXIT

includes=(
    "-I$core/cores/arduino"
    "-I$core/variants/standard"
    "-I$core/libraries/SoftwareSerial/src"
    "-I$core/libraries/EEPROM/src"
    "-I$source_dir"
)
cpp_flags=(-c -std=gnu++11 -mmcu=atmega328p -DF_CPU=16000000L
    -DANDRUINO_D2_UPDI_SWITCH -Os
    -ffunction-sections -fdata-sections -fno-exceptions)
c_flags=(-c -std=gnu11 -mmcu=atmega328p -DF_CPU=16000000L -Os
    -ffunction-sections -fdata-sections)
objects=()
found_entry_source=0

while IFS= read -r input; do
    object_name="$(basename -- "${input%.cpp}").o"
    object="$build_dir/$object_name"
    if [[ "$object_name" == "jtag2updi.o" ]]; then
        input="$source_dir/jtag2updi.ino"
        "$gxx" -x c++ "${cpp_flags[@]}" "${includes[@]}" -o "$object" "$input"
        found_entry_source=1
    else
        "$gxx" "${cpp_flags[@]}" "${includes[@]}" -o "$object" "$input"
    fi
    objects+=("$object")
done < <(find "$source_dir" -maxdepth 1 -type f -name '*.cpp' -print | LC_ALL=C sort -f)

if [[ "$found_entry_source" -ne 1 ]]; then
    echo "Missing jtag2updi.cpp in strict master source directory: $source_dir" >&2
    exit 1
fi

while IFS= read -r input; do
    object="$build_dir/core-$(basename -- "${input%.cpp}").o"
    "$gxx" "${cpp_flags[@]}" "${includes[@]}" -o "$object" "$input"
    objects+=("$object")
done < <(find "$core/cores/arduino" -maxdepth 1 -type f -name '*.cpp' \
    ! -name 'main.cpp' -print | LC_ALL=C sort -f)

while IFS= read -r input; do
    object="$build_dir/core-$(basename -- "${input%.c}").o"
    "$gcc" "${c_flags[@]}" "${includes[@]}" -o "$object" "$input"
    objects+=("$object")
done < <(find "$core/cores/arduino" -maxdepth 1 -type f -name '*.c' -print | LC_ALL=C sort -f)

for library in SoftwareSerial EEPROM; do
    library_dir="$core/libraries/$library/src"
    if [[ -d "$library_dir" ]]; then
        while IFS= read -r input; do
            object="$build_dir/lib-$(basename -- "${input%.cpp}").o"
            "$gxx" "${cpp_flags[@]}" "${includes[@]}" -o "$object" "$input"
            objects+=("$object")
        done < <(find "$library_dir" -maxdepth 1 -type f -name '*.cpp' -print | LC_ALL=C sort -f)
    fi
done

elf="$build_dir/jtag2updi.elf"
built_hex="$build_dir/jtag2updi-fixed.hex"
"$gxx" -mmcu=atmega328p -Os -Wl,--gc-sections -o "$elf" "${objects[@]}"
"$objcopy" -O ihex -R .eeprom "$elf" "$built_hex"

actual_sha256="$(sha256sum -- "$built_hex" | awk '{print $1}')"
if [[ "$actual_sha256" != "$expected_sha256" ]]; then
    echo "D2-switch master build hash mismatch." >&2
    echo "Expected: $expected_sha256" >&2
    echo "Actual:   $actual_sha256" >&2
    exit 1
fi

cp -- "$built_hex" "$output_hex"
echo "Built D2-switch master from $source_dir/jtag2updi.ino"
echo "HEX: $output_hex"
echo "SHA-256: $actual_sha256"
