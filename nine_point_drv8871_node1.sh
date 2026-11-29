#!/data/data/com.termux/files/usr/bin/bash
set -euo pipefail

script_dir="$(cd -- "$(dirname -- "$0")" && pwd -P)"
sketch_root="${ANDRUINO_SKETCH_ROOT:-/storage/emulated/0/Download/andruino}"

export PATH="$script_dir/bin:$HOME/bin:$PATH"
export NODE_SKETCH="$sketch_root/attiny1614/DRV8871AS5600Node1/DRV8871AS5600Node1.ino"
export NODE_VERSION="ATTINY1614-DRV8871-AS5600-1"
export VALVE_PULSE_MS="${DRV8871_VALVE_PULSE_MS:-100}"

exec bash "$script_dir/nine_point_l298_node1.sh" "$@"
