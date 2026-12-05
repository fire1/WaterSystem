# NTC wiring

Bench check for the four WellWare temperature inputs, before the probe is fitted on the tank. The numbers are what `ntcCelsius()` in `Ntc.h` reports. The curve is the DS18B20 fit from the Uno accuracy test: 10 kΩ from 5 V to the pin, NTC to ground.

## Circuit

Each of A0–A3 has its own divider. A4 and A5 are spare and have no divider.

```
AVCC 5 V ---- 10 kΩ ----+---- A0 / A1 / A2 / A3
                        |
                       NTC
                        |
                       GND
```

The 10 kΩ is `NTC_DIVIDER_OHM`. The NTC is the lower resistor, from the analog pin to ground. Feed the divider from the same 5 V as AVCC. The sketch never changes the ADC reference, so the reference is AVCC, and the formula uses 5.0 V.

ATmega8, DIP-28:

| Signal | Pin |
| --- | --- |
| A0, hood air | 23, PC0 |
| A1, bottom water | 24, PC1 |
| A2, pump head | 25, PC2 |
| A3, outside air | 26, PC3 |
| AVCC | 20 |
| VCC | 7 |
| GND | 8 and 22 |

Leave AREF, pin 21, open. Do not tie it to another voltage.

An open NTC leaves the pin at 5 V. An ADC reading above 1016 is sent as missing (`32767`). A shorted NTC holds the pin at 0 V. An ADC reading below 8 is missing. A computed temperature below −40 °C or above 100 °C is also sent as missing.

The first two samples on a channel are discarded. The channel is then sent as missing until the reading has stayed within 0.5 °C for 120 seconds. After that, WellWare sends the live temperature.

## What the firmware reports

Resistance is `(10000 × V) / (5 − V)`. Temperature is the straight 1/T line through the neighbouring points below. These four points are the settled DS18B20 checks for this NTC and this 10 kΩ resistor.

| Volts | ADC | Ohms | Reported °C |
| ---: | ---: | ---: | ---: |
| 1.63 | 333 | 4819 | 23.0 |
| 1.94 | 397 | 6332 | 20.7 |
| 2.49 | 510 | 9922 | 7.2 |
| 2.50 | 512 | 10000 | 7.0 |
| 2.77 | 568 | 12456 | 2.7 |

The ready lines from that same board agreed with a DS18B20 within 0.2 °C: 20.8 against 21.0, 7.2 against 7.3, and 1.9 against 2.0.

Hotter than 23 °C, the 20.7–23 °C segment is not extended. Beta 3985 continues from 4819 Ω. That is the cold-end fit of this NTC, and it is what the SSR heatsink uses above room temperature. On the 10 kΩ divider, about ADC 193 is 40 °C and about ADC 40 is 90 °C.
