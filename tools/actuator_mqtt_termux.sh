#!/data/data/com.termux/files/usr/bin/bash
set -eu

export ANDRUINO_MQTT_HOST="${ANDRUINO_MQTT_HOST:-v91c1618.ala.eu-central-1.emqxsl.com}"
export ANDRUINO_MQTT_DEVICE_ID="${ANDRUINO_MQTT_DEVICE_ID:-actuator-node-1}"
export ANDRUINO_MQTT_USERNAME="${ANDRUINO_MQTT_USERNAME:-termux-phone}"
export ANDRUINO_MQTT_CA_FILE="${ANDRUINO_MQTT_CA_FILE:-$HOME/storage/downloads/AndruinoActuator/emqxsl-ca.crt}"

password_dir="$HOME/.config/andruino-mqtt"
password_file="$password_dir/password"

save_password() {
  local password confirm temp_file

  if ! read -r -s -p 'Termux MQTT password (hidden): ' password; then
    printf '\nCould not read the password.\n' >&2
    return 2
  fi
  printf '\n'
  if [ -z "$password" ]; then
    printf 'Password must not be empty.\n' >&2
    return 2
  fi
  if ! read -r -s -p 'Confirm MQTT password (hidden): ' confirm; then
    printf '\nCould not read the password confirmation.\n' >&2
    return 2
  fi
  printf '\n'
  if [ "$password" != "$confirm" ]; then
    printf 'Passwords did not match; nothing was saved.\n' >&2
    unset password confirm
    return 2
  fi

  if [ -L "$password_dir" ] || [ -L "$password_file" ] || {
    [ -e "$password_file" ] && [ ! -f "$password_file" ]
  }; then
    printf 'Refusing to save to a symlink or non-file password path.\n' >&2
    unset password confirm
    return 2
  fi

  umask 077
  if ! mkdir -p -- "$password_dir" || ! chmod 700 -- "$password_dir"; then
    printf 'Could not secure the password directory.\n' >&2
    unset password confirm
    return 1
  fi
  if ! temp_file=$(mktemp "$password_dir/password.XXXXXX"); then
    printf 'Could not create a temporary password file.\n' >&2
    unset password confirm
    return 1
  fi
  trap 'if [ -n "${temp_file:-}" ]; then rm -f -- "$temp_file"; fi' EXIT
  if ! printf '%s\n' "$password" > "$temp_file" ||
    ! chmod 600 -- "$temp_file" ||
    ! mv -f -- "$temp_file" "$password_file"; then
    printf 'Could not save the password securely.\n' >&2
    unset password confirm
    return 1
  fi
  temp_file=
  trap - EXIT
  unset password confirm
  printf 'Password saved in Termux private storage.\n'
}

if [ "${1:-}" = "--save-password" ]; then
  if [ "$#" -ne 1 ]; then
    printf 'Usage: %s --save-password\n' "$0" >&2
    exit 2
  fi
  save_password
  exit $?
fi

if [ "${1:-}" = "--forget-password" ]; then
  if [ "$#" -ne 1 ]; then
    printf 'Usage: %s --forget-password\n' "$0" >&2
    exit 2
  fi
  if [ -L "$password_dir" ] || [ -L "$password_file" ]; then
    printf 'Refusing to remove a symlinked password path.\n' >&2
    exit 2
  fi
  if [ -e "$password_file" ]; then
    if ! rm -f -- "$password_file"; then
      printf 'Could not remove the saved password.\n' >&2
      exit 1
    fi
  fi
  printf 'Saved password removed.\n'
  exit 0
fi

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

if [ -z "${ANDRUINO_MQTT_PASSWORD:-}" ]; then
  if [ -e "$password_file" ] || [ -L "$password_file" ]; then
    if [ -L "$password_dir" ] || [ -L "$password_file" ] || [ ! -f "$password_file" ]; then
      printf 'Saved password path is not a regular private file.\n' >&2
      exit 2
    fi
    if ! chmod 700 -- "$password_dir" || ! chmod 600 -- "$password_file"; then
      printf 'Could not secure the saved password path.\n' >&2
      exit 2
    fi
    if ! IFS= read -r ANDRUINO_MQTT_PASSWORD < "$password_file"; then
      if [ -z "$ANDRUINO_MQTT_PASSWORD" ]; then
        printf 'Saved password file is empty; run --save-password again.\n' >&2
        exit 2
      fi
    fi
    if [ -z "$ANDRUINO_MQTT_PASSWORD" ]; then
      printf 'Saved password file is empty; run --save-password again.\n' >&2
      exit 2
    fi
  else
    if ! read -r -s -p 'Termux MQTT password (hidden): ' ANDRUINO_MQTT_PASSWORD; then
      printf '\nCould not read the MQTT password.\n' >&2
      exit 2
    fi
    printf '\n'
  fi
fi
if [ -z "$ANDRUINO_MQTT_PASSWORD" ]; then
  printf 'MQTT password must not be empty.\n' >&2
  exit 2
fi
export ANDRUINO_MQTT_PASSWORD

exec "$python" "$client" "$@"
