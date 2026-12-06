#!/bin/bash
# Read a WellWare ATmega8 on USB-serial at 9600 and ask for temperatures.
# Usage: ./test-uart.sh [/dev/ttyUSB0]
set -euo pipefail

PORT="${1:-/dev/ttyUSB0}"

if [[ ! -c "$PORT" ]]; then
  echo "No serial port at $PORT" >&2
  exit 1
fi
if [[ ! -r "$PORT" || ! -w "$PORT" ]]; then
  echo "Cannot open $PORT. Run: sudo chmod a+rw $PORT" >&2
  exit 1
fi

exec python3 - "$PORT" << 'PY'
import os, sys, termios, time

port = sys.argv[1]
fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
attrs = termios.tcgetattr(fd)
attrs[0] = 0
attrs[1] = 0
attrs[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
attrs[3] = 0
attrs[4] = termios.B9600
attrs[5] = termios.B9600
attrs[6][termios.VMIN] = 0
attrs[6][termios.VTIME] = 0
termios.tcsetattr(fd, termios.TCSANOW, attrs)
termios.tcflush(fd, termios.TCIOFLUSH)

def read_for(seconds):
    end = time.time() + seconds
    buf = bytearray()
    while time.time() < end:
        chunk = os.read(fd, 128)
        if chunk:
            buf += chunk
        else:
            time.sleep(0.02)
    return bytes(buf)

def show(label, data):
    if not data:
        print(f"{label}: nothing")
        return
    print(f"{label}: {data.hex(' ')}  ({len(data)} bytes)")
    i = 0
    while i + 5 <= len(data):
        if data[i] == 0xA5 and data[i + 1] == 0x48 and data[i + 2] == 0x49:
            print(f"  hello, connected mask {data[i + 3]:08b}")
            i += 5
            continue
        break
    i = 0
    while i + 12 <= len(data):
        if data[i] == 0xA5 and data[i + 1] == 0x02 and data[i + 2] == 4:
            names = ("hood", "bottom", "pump", "outside")
            for n in range(4):
                raw = (data[i + 3 + n * 2] << 8) | data[i + 4 + n * 2]
                if raw >= 0x8000:
                    raw -= 0x10000
                if raw == 32767:
                    print(f"  {names[n]}: missing")
                else:
                    print(f"  {names[n]}: {raw / 10:.1f} C")
            i += 12
            continue
        i += 1

print(f"{port} at 9600")
print("Reset the ATmega8 now: short pin 1 to GND. Listening 4 seconds.")
show("boot", read_for(4))
os.write(fd, bytes([0x02]))
print("sent 02")
show("reply", read_for(2))
os.close(fd)
PY
