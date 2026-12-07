#!/bin/bash
# Compile WellWare for 4.332 MHz, then flash it through urboot on the CH340.
# The ATmega8 has no STK500 bootloader. Ordinary arduino-cli upload will not sync.
# Close the serial monitor first. WellWare.md.
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="/tmp/wellware-4332"
hex="${build}/WellWare.ino.hex"
port=""

while [[ $# -gt 0 ]]; do
  case "$1" in
    -p|--port)
      if [[ $# -lt 2 || -z "${2:-}" ]]; then
        echo "Usage: WellWare/bin/upload.sh [-p PORT]" >&2
        exit 1
      fi
      port="$2"
      shift 2
      ;;
    --port=*)
      port="${1#--port=}"
      if [[ -z "$port" ]]; then
        echo "Usage: WellWare/bin/upload.sh [-p PORT]" >&2
        exit 1
      fi
      shift
      ;;
    -h|--help)
      echo "Usage: WellWare/bin/upload.sh [-p PORT]"
      echo "Compiles for the 4.332 MHz crystal, then uploads with urclock at 9600."
      echo "PORT is the CH340, for example /dev/ttyUSB0. Not the Mega, and not the Uno ISP port."
      echo "With no -p, the 1a86 USB-serial adapter is used, or else the first /dev/ttyUSB."
      exit 0
      ;;
    *)
      echo "Unknown argument: $1" >&2
      echo "Usage: WellWare/bin/upload.sh [-p PORT]" >&2
      exit 1
      ;;
  esac
done

if [[ -z "$port" ]]; then
  for link in /dev/serial/by-id/usb-1a86_USB_Serial-if00-port0 \
              /dev/serial/by-id/usb-1a86_USB2.0-Serial-if00-port0; do
    if [[ -e "$link" ]]; then
      port="$link"
      break
    fi
  done
fi

if [[ -z "$port" ]]; then
  for dev in /dev/ttyUSB*; do
    if [[ -c "$dev" ]]; then
      port="$dev"
      break
    fi
  done
fi

if [[ -z "$port" || ! -c "$port" ]]; then
  echo "No WellWare serial adapter found. Plug in the CH340 or pass -p /dev/ttyUSB0." >&2
  exit 1
fi

if [[ ! -r "$port" || ! -w "$port" ]]; then
  echo "Cannot open $port. Run: sudo chmod a+rw $port" >&2
  exit 1
fi

avrdude_bin="$(ls -d "$HOME"/.arduino15/packages/arduino/tools/avrdude/*/bin/avrdude 2>/dev/null | sort -V | tail -n 1)"
if [[ -z "$avrdude_bin" || ! -x "$avrdude_bin" ]]; then
  echo "arduino-cli avrdude was not found under ~/.arduino15." >&2
  exit 1
fi
avrdude_conf="${avrdude_bin%/bin/avrdude}/etc/avrdude.conf"

"$here/compile.sh"

if [[ ! -f "$hex" ]]; then
  echo "Compile did not write $hex" >&2
  exit 1
fi

echo "Uploading WellWare to ${port}"
"$avrdude_bin" -C "$avrdude_conf" \
  -c urclock -p m8 -P "$port" -b 9600 -D -xnometadata \
  -U "flash:w:${hex}:i"
