# Bench ATmega8 hardware

Private bench notes. This file is tracked as private notes. Other files in this folder stay gitignored. The public WellWare description stays in `WellWare/WellWare.md`.

## Crystal fitted 2026-12-06

Marking, as read on the can: Philips `4000`, second line `04093.5350`.

Philips HC-49/U marking is: line 1 `PHILIPS`, line 2 the frequency in kHz for a fundamental crystal, line 3 the last five digits of the catalogue number plus the factory date code.

`4000` is 4000.000 kHz, that is 4.000 MHz, fundamental mode. `04093` is catalogue number **4322 143 04093**. Philips lists that part as 4000.000 kHz, load capacitance **30 pF**, general purpose / digital tuning. The adjustment tolerance of this series is tens of ppm (±25 ppm on the 4000.000 kHz / 04093 row in the 1986 quartz handbook).

A quartz crystal cannot be pulled 8% by the load capacitors. The specified load is 30 pF. Two capacitors of about 56 pF (plus a few picofarads of stray) meet that. 22 pF capacitors land near 15 pF and shift the frequency by hundreds of ppm, which is still a clean 9600 baud.

## Clock the chip is actually running

`Test/Test.ino` prints `hi` every 300 ms. It was built as MiniCore ATmega8, External 4 MHz (`F_CPU=4000000`), `Serial.begin(9600)`. That programs UBRR 51 with double speed, so the bit rate is `F_CPU / 416`.

On the CH340 (`1a86:7523`, `/dev/ttyUSB0`) a 9600 listen is broken characters. A 10400 listen is exact `hi` plus CR LF, three lines in 0.85 s. That rate is `10400 × 416 ≈ 4.326 MHz`.

The oscillator in use is the previous ~4.332 MHz crystal. The Philips 4.000 MHz part is not the one clocking the chip: it is not across XTAL1 (pin 9, PB6) and XTAL2 (pin 10, PB7), or the old crystal is still in that circuit.

## Reset from the USB-TTL DTR pin

Pin 1 needs a 10 kΩ pull-up to 5 V. DTR must not land straight on pin 1. A stick that holds DTR low while the serial port is open then holds the chip in reset: upload still works, because avrdude only pulses reset, and the sketch never runs so the UART stays silent.

Put a 100 nF ceramic capacitor in series: adapter DTR, capacitor, pin 1. The falling edge resets the chip, then the 10 kΩ pull-up lets pin 1 rise again. A 1N4148 from pin 1 to 5 V, band toward 5 V, clips the positive kick when DTR rises. Do not add the 10 µF from pin 1 to GND. That part is only for the Uno while it is the ISP programmer, and on this chip it swallows the reset pulse.

If unplugging DTR makes the older stick print `hi`, this capacitor is the fix. If it still stays silent with DTR unplugged, the stick is buffering and the reset wiring is not the cause.

## UART adapter

The CH340 link works. Broken characters at 9600 are the 8% baud error from the 4.332 MHz clock against a 4.000 MHz compile. Build with `F_CPU=4332000` and `Serial.begin(9600)` is about 9670 baud, which a 9600 monitor can read.

MiniCore menu **External 4 MHz** compiles for 4.000 MHz and uploads urclock at 9600. **External 16 MHz** uploads at 115200, which this clock cannot answer.
