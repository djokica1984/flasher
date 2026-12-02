#!/data/data/com.termux/files/usr/bin/bash
set -eu

export ANDRUINO_MQTT_HOST="${ANDRUINO_MQTT_HOST:-v91c1618.ala.eu-central-1.emqxsl.com}"
export ANDRUINO_MQTT_DEVICE_ID="${ANDRUINO_MQTT_DEVICE_ID:-actuator-node-1}"
export ANDRUINO_MQTT_USERNAME="${ANDRUINO_MQTT_USERNAME:-termux-phone}"
export ANDRUINO_MQTT_CA_FILE="${ANDRUINO_MQTT_CA_FILE:-$HOME/storage/downloads/AndruinoActuator/emqxsl-ca.crt}"

if [ ! -r "$ANDRUINO_MQTT_CA_FILE" ]; then
  printf 'CA file not found. Run termux-setup-storage and check Downloads/AndruinoActuator.\n' >&2
  exit 2
fi

script_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
client="$script_dir/actuator_mqtt_cli.py"
if [ ! -r "$client" ]; then
  printf 'MQTT client not found: %s\n' "$client" >&2
  exit 2
fi

python="$HOME/.venvs/andruino-mqtt/bin/python"
if [ ! -x "$python" ]; then
  python=python
fi

read -r -s -p 'Termux MQTT password (hidden, not saved): ' ANDRUINO_MQTT_PASSWORD
printf '\n'
export ANDRUINO_MQTT_PASSWORD

exec "$python" "$client" "$@"
