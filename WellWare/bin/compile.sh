#!/bin/bash
# Build WellWare for the 4.332 MHz crystal. The stock ATmega8 board is 16 MHz,
# and that image talks near 2600 baud on this chip. WellWare.md.
set -euo pipefail

sketch="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="/tmp/wellware-4332"
fqbn="arduino:avr:atmegang:cpu=atmega8"

echo "Compiling WellWare for ${fqbn} at 4.332 MHz"
arduino-cli compile \
  --fqbn "$fqbn" \
  --build-property build.f_cpu=4332000L \
  --build-path "$build" \
  "$sketch"

echo "Hex: ${build}/WellWare.ino.hex"
