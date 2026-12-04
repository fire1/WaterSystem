#!/bin/bash
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$root"

fqbn="arduino:avr:mega:cpu=atmega2560"
port=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    -p|--port)
      if [[ $# -lt 2 || -z "${2:-}" ]]; then
        echo "Usage: bin/upload.sh [-p PORT]" >&2
        exit 1
      fi
      port="$2"
      shift 2
      ;;
    --port=*)
      port="${1#--port=}"
      if [[ -z "$port" ]]; then
        echo "Usage: bin/upload.sh [-p PORT]" >&2
        exit 1
      fi
      shift
      ;;
    -h|--help)
      echo "Usage: bin/upload.sh [-p PORT]"
      echo "PORT is the Mega's serial device, for example /dev/ttyACM0."
      echo "With no -p, the first detected Mega 2560 is used."
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      echo "Usage: bin/upload.sh [-p PORT]" >&2
      exit 1
      ;;
  esac
done

if [[ -z "$port" ]]; then
  port="$(arduino-cli board list --format json | jq -r '
    first(
      .detected_ports[]
      | select(any(.matching_boards[]?; .fqbn | startswith("arduino:avr:mega")))
      | .port.address
    ) // empty
  ')"
fi

if [[ -z "$port" ]]; then
  echo "No Mega 2560 found. Plug it in or pass -p /dev/ttyACM0." >&2
  arduino-cli board list >&2 || true
  exit 1
fi

echo "Compiling Master for ${fqbn}"
arduino-cli compile -b "$fqbn" Master

echo "Uploading Master to ${port}"
arduino-cli upload -b "$fqbn" -p "$port" Master
