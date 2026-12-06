#!/bin/bash
# Read a WellWare ATmega8 on USB-serial at 9600 and ask for temperatures.
# Three NTCs: address 0x00 well water (buoy at the surface), 0x01 outside, 0x02 main pump.
# The wire is binary. Names below are printed on this PC only.
# Hello is 5 bytes. The 0x02 reply is 13 bytes: mark, 0x02, count 3,
# then address + int16 for each sensor, then the checksum.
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

# Printed labels only. The frame carries address bytes 0x00, 0x01, 0x02.
SLOTS = ("water", "outside", "main pump")
TEMP_LEN = 13

def checksum(blob):
    return sum(blob) & 0xFF

def deci(hi, lo):
    raw = (hi << 8) | lo
    if raw >= 0x8000:
        raw -= 0x10000
    return raw

def show(label, data):
    if not data:
        print(f"{label}: nothing")
        return
    print(f"{label}: {data.hex(' ')}  ({len(data)} bytes)")
    i = 0
    while i < len(data):
        if data[i] != 0xA5 or i + 5 > len(data):
            i += 1
            continue
        if data[i + 1] == 0x48 and data[i + 2] == 0x49:
            if checksum(data[i:i + 4]) != data[i + 4]:
                print("  hello: bad checksum")
                i += 1
                continue
            mask = data[i + 3]
            bits = ", ".join(
                f"{name} {'connected' if mask & (1 << n) else 'not connected'}"
                for n, name in enumerate(SLOTS)
            )
            print(f"  hello: {bits}")
            i += 5
            continue
        if i + TEMP_LEN <= len(data) and data[i + 1] == 0x02 and data[i + 2] == 3:
            if checksum(data[i:i + TEMP_LEN - 1]) != data[i + TEMP_LEN - 1]:
                print("  temperatures: bad checksum")
                i += 1
                continue
            for n, name in enumerate(SLOTS):
                at = i + 3 + n * 3
                addr = data[at]
                raw = deci(data[at + 1], data[at + 2])
                shown = "missing" if raw == 32767 else f"{raw / 10:.1f} C"
                if addr == n:
                    print(f"  address {addr:02x} {name}: {shown}")
                else:
                    print(f"  address {addr:02x} (expected {n:02x}) {name}: {shown}")
            i += TEMP_LEN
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
