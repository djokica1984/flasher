#!/usr/bin/env bash
set -euo pipefail

usage="Usage: build-external-hv-master.sh SOURCE_DIR OUTPUT_HEX [--dlloydev-timing|--chip-erase|--force-chip-erase|--force-chip-erase-115k|--power-on-115k|--power-on-57600|--sense-a7|--sense-a7-release|--timing-225k|--timing-57600|--sense-a6|--sense-bandgap|--sense-bandgap-d2-high]"
source_dir="${1:?$usage}"
output_hex="${2:?$usage}"
if (( $# > 3 )) || [[ "${3:-}" != "" && "${3:-}" != "--dlloydev-timing" && "${3:-}" != "--chip-erase" && "${3:-}" != "--force-chip-erase" && "${3:-}" != "--force-chip-erase-115k" && "${3:-}" != "--power-on-115k" && "${3:-}" != "--power-on-57600" && "${3:-}" != "--sense-a7" && "${3:-}" != "--sense-a7-release" && "${3:-}" != "--timing-225k" && "${3:-}" != "--timing-57600" && "${3:-}" != "--sense-a6" && "${3:-}" != "--sense-bandgap" && "${3:-}" != "--sense-bandgap-d2-high" ]]; then
    echo "$usage" >&2
    exit 1
fi
expected_sha256="206fcc81f6f27e5b336c06c707729a4cb231c079f1265ab34dd40861d58a9e1c"
if [[ "${3:-}" == "--dlloydev-timing" ]]; then
    expected_sha256="0eb791dbc75dca7583f8e32b4f8657a73c712318f328a953cc0500556db876c1"
elif [[ "${3:-}" == "--chip-erase" ]]; then
    expected_sha256="276ebc8d946a07130bfb47e4fa65f917755d3819a95acad7ea5b2eed17360355"
elif [[ "${3:-}" == "--force-chip-erase" ]]; then
    expected_sha256="2688f428dbf3503a0c05e8d3522b51267cf4f435450cad6529dd3cfe6c2b8d9d"
elif [[ "${3:-}" == "--force-chip-erase-115k" ]]; then
    expected_sha256="9dc7078eead25a848b0fe1ff5663101713fe264bb39daaa3b0e528d1a865a1e9"
elif [[ "${3:-}" == "--power-on-115k" ]]; then
    expected_sha256="56566262faac2bd25c2c6863faa6577ff46b97af6219b1e96dae2ccddf95216e"
elif [[ "${3:-}" == "--power-on-57600" ]]; then
    expected_sha256="3db93d2593388f8f436f528b86bd2021122eaa01081a17040c6b87cc79412702"
elif [[ "${3:-}" == "--sense-a7" ]]; then
    expected_sha256="913a5565c888441aecaf5dd7d9adad3547feb79a75413132ea480caf4d27d915"
elif [[ "${3:-}" == "--sense-a7-release" ]]; then
    expected_sha256="f118dca03c66468f46eb13a8dd17a34c223e1a3cde4e58b20a039285f0fa4e5f"
elif [[ "${3:-}" == "--timing-225k" ]]; then
    expected_sha256="4b28f4a846d784c83759fa05a0aab8ccddbb098d597c4dcc8ee368786831bfa9"
elif [[ "${3:-}" == "--timing-57600" ]]; then
    expected_sha256="e6497d282fe880b18da0cb665b17e2a99c4b0385888c25f86d3994a8d724c363"
elif [[ "${3:-}" == "--sense-a6" ]]; then
    expected_sha256="1c7d29e453b5e1c1385e2dc839c7a6caf5c5bf8891c006d53fa9a4374286c964"
elif [[ "${3:-}" == "--sense-bandgap" ]]; then
    expected_sha256="308fbd0e09c696cfbcc02caf97648ae6d11defa62e45b1bb46f23efadde67e53"
elif [[ "${3:-}" == "--sense-bandgap-d2-high" ]]; then
    expected_sha256="89447f72379024304077654ced88529e8eadd906b526c1f2ac1e4b1a661a5af6"
fi

if [[ ! -f "$source_dir/jtag2updi.ino" ]]; then
    echo "Missing external-HV Nano sketch entry point: $source_dir/jtag2updi.ino" >&2
    exit 1
fi

arduino_root="${ARDUINO15_DIR:-$HOME/.arduino15}"
core="$arduino_root/packages/arduino/hardware/avr/1.8.8"
tool="$arduino_root/packages/arduino/tools/avr-gcc/7.3.0-atmel3.6.1-arduino7"
gcc="$tool/bin/avr-gcc"
gxx="$tool/bin/avr-g++"
objcopy="$tool/bin/avr-objcopy"
size="$tool/bin/avr-size"

for path in "$core/cores/arduino/Arduino.h" "$gcc" "$gxx" "$objcopy" "$size"; do
    if [[ ! -f "$path" ]]; then
        echo "Missing external-HV build dependency: $path" >&2
        exit 1
    fi
done

output_dir="$(dirname -- "$output_hex")"
mkdir -p -- "$output_dir"
build_dir="$(mktemp -d "$output_dir/.external-hv-nano-build.XXXXXX")"
trap 'rm -rf -- "$build_dir"' EXIT

includes=(
    "-I$core/cores/arduino"
    "-I$core/variants/standard"
    "-I$core/libraries/SoftwareSerial/src"
    "-I$core/libraries/EEPROM/src"
    "-I$source_dir"
)
objects=()
cpp_flags=(-c -std=gnu++11 -mmcu=atmega328p -DF_CPU=16000000L -Os
    -ffunction-sections -fdata-sections -fno-exceptions)
if [[ "${3:-}" == "--dlloydev-timing" || "${3:-}" == "--chip-erase" || "${3:-}" == "--force-chip-erase" || "${3:-}" == "--force-chip-erase-115k" || "${3:-}" == "--power-on-115k" || "${3:-}" == "--power-on-57600" || "${3:-}" == "--sense-a7" || "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DEXTERNAL_HV_DLLOYDEV_TIMING)
fi
if [[ "${3:-}" == "--chip-erase" || "${3:-}" == "--force-chip-erase" || "${3:-}" == "--force-chip-erase-115k" || "${3:-}" == "--power-on-115k" || "${3:-}" == "--power-on-57600" || "${3:-}" == "--sense-a7" || "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DEXTERNAL_HV_CHIP_ERASE)
fi
if [[ "${3:-}" == "--force-chip-erase" || "${3:-}" == "--force-chip-erase-115k" || "${3:-}" == "--power-on-115k" || "${3:-}" == "--power-on-57600" || "${3:-}" == "--sense-a7" || "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DEXTERNAL_HV_FORCE_ERASE)
fi
if [[ "${3:-}" == "--force-chip-erase-115k" || "${3:-}" == "--power-on-115k" ]]; then
    cpp_flags+=(-DUPDI_BAUD=115200U)
elif [[ "${3:-}" == "--power-on-57600" || "${3:-}" == "--sense-a7" || "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DUPDI_BAUD=57600U)
fi
if [[ "${3:-}" == "--power-on-115k" || "${3:-}" == "--power-on-57600" || "${3:-}" == "--sense-a7" || "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DEXTERNAL_POWER_ON_DEFAULT)
fi
if [[ "${3:-}" == "--sense-a7" || "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DEXTERNAL_UPDI_A7_SENSE)
fi
if [[ "${3:-}" == "--sense-a7-release" ]]; then
    cpp_flags+=(-DEXTERNAL_UPDI_A7_RELEASE)
fi
if [[ "${3:-}" == "--timing-225k" || "${3:-}" == "--timing-57600" ]]; then
    cpp_flags+=(-DEXTERNAL_HV_DLLOYDEV_TIMING -DEXTERNAL_HV_CHIP_ERASE
        -DEXTERNAL_HV_FORCE_ERASE -DEXTERNAL_POWER_ON_DEFAULT
        -DEXTERNAL_UPDI_A7_SENSE -DEXTERNAL_UPDI_A7_RELEASE
        -DEXTERNAL_HV_DATASHEET_TIMING)
    if [[ "${3:-}" == "--timing-57600" ]]; then
        cpp_flags+=(-DUPDI_BAUD=57600U)
    fi
fi
if [[ "${3:-}" == "--sense-a6" || "${3:-}" == "--sense-bandgap" || "${3:-}" == "--sense-bandgap-d2-high" ]]; then
    cpp_flags+=(-DEXTERNAL_HV_DLLOYDEV_TIMING -DEXTERNAL_HV_CHIP_ERASE
        -DEXTERNAL_HV_FORCE_ERASE -DEXTERNAL_POWER_ON_DEFAULT
        -DEXTERNAL_UPDI_A7_SENSE -DEXTERNAL_UPDI_A7_RELEASE
        -DEXTERNAL_UPDI_A6_SENSE -DUPDI_BAUD=57600U)
fi
if [[ "${3:-}" == "--sense-bandgap" || "${3:-}" == "--sense-bandgap-d2-high" ]]; then
    cpp_flags+=(-DEXTERNAL_UPDI_VREF_SENSE)
fi
if [[ "${3:-}" == "--sense-bandgap-d2-high" ]]; then
    cpp_flags+=(-DEXTERNAL_DATA_ACTIVE_HIGH=1)
fi
c_flags=(-c -std=gnu11 -mmcu=atmega328p -DF_CPU=16000000L -Os
    -ffunction-sections -fdata-sections)

compile_cpp() {
    local input="$1"
    local object_name="$2"
    local object="$build_dir/$object_name"
    "$gxx" "${cpp_flags[@]}" "${includes[@]}" -o "$object" "$input"
    objects+=("$object")
}

while IFS= read -r input; do
    compile_cpp "$input" "$(basename -- "${input%.cpp}").o"
done < <(find "$source_dir" -maxdepth 1 -type f -name '*.cpp' -print | LC_ALL=C sort -f)

while IFS= read -r input; do
    compile_cpp "$input" "core-$(basename -- "${input%.cpp}").o"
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
            compile_cpp "$input" "lib-$(basename -- "${input%.cpp}").o"
        done < <(find "$library_dir" -maxdepth 1 -type f -name '*.cpp' -print | LC_ALL=C sort -f)
    fi
done

elf="$build_dir/jtag2updi.elf"
built_hex="$build_dir/jtag2updi.ino.hex"
"$gxx" -mmcu=atmega328p -Os -Wl,--gc-sections -o "$elf" "${objects[@]}"
static_ram="$("$size" -A "$elf" | awk '$1 == ".data" || $1 == ".bss" || $1 == ".noinit" { total += $2 } END { print total + 0 }')"
if (( static_ram > 1280 )); then
    echo "External-HV Nano static RAM exceeds 1280 bytes: $static_ram" >&2
    exit 1
fi
echo "Static RAM: $static_ram bytes; $((2048 - static_ram)) bytes remain for stack and heap"
"$objcopy" -O ihex -R .eeprom "$elf" "$built_hex"
if [[ ! -s "$built_hex" ]]; then
    echo "External-HV build did not produce a non-empty HEX file." >&2
    exit 1
fi

actual_sha256="$(sha256sum -- "$built_hex" | awk '{print $1}')"
if [[ "$actual_sha256" != "$expected_sha256" ]]; then
    echo "External-HV Nano build hash mismatch." >&2
    echo "Expected: $expected_sha256" >&2
    echo "Actual:   $actual_sha256" >&2
    exit 1
fi

cp -- "$built_hex" "$output_hex"
echo "Built experimental external-HV Nano image from $source_dir"
echo "HEX: $output_hex"
echo "SHA-256: $actual_sha256"
