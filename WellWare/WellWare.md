# WellWare

WellWare is an ATmega8 on the well ultrasonic cable. It reads up to four NTC sensors and sends those temperatures to the Mega. The Mega uses them to decide when Defrost should run the well pump, so the well tank does not freeze.

It is not the main-tank slave. That slave stays on pin 8 (power) and pin 10 (4800, inverted, one distance byte).

## Wiring

| | |
| --- | --- |
| Mega | `Serial3`, pin 14 TX, pin 15 RX |
| Speed | 9600, normal polarity |
| WellWare UART | hardware USART (`PD0` RX, `PD1` TX) |
| Power | the probe has its own 5 V. Pin 15 is data, not power |

The ultrasonic module already answers `0x01`, `0x00`, and `0x55`. WellWare does not answer those. After every transmit it releases `PD1` (TX disabled, pin set to input) so the sensor can drive the Mega's RX. Two transmitters must not drive pin 15 at once.

## Boot hello

On startup WellWare sends one hello, then repeats it at 400 ms and 1200 ms, and releases TX after each one. The Mega's own `setup` spends about two seconds in the menu and a bit more on the heater and the display, so the Mega keeps `Serial3` open from `Read::begin` and drains the RX buffer for 6 seconds, or until the hello arrives. It does not send `0x01` during that wait.

Hello, 5 bytes:

| Byte | Value |
| --- | --- |
| 0 | `0xA5` (not `0xFF`, so it cannot be a distance frame) |
| 1 | `'H'` |
| 2 | `'I'` |
| 3 | connected mask, bit 0 = A0 … bit 3 = A3 |
| 4 | checksum, low 8 bits of the sum of the previous bytes |

A hello means the probe is present. No hello means Defrost keeps the air-temperature rule (run the 12 min / 50 min cycle only while the RTC air is at or below 17 °C).

## Temperature reply

When no distance read is in progress, and about every 30 seconds, the Mega flushes pin 15 and sends `0x02`. WellWare drives TX, replies, and releases TX. The Mega does not send `0x01` on that same pass. A frame that starts with `0xA5` is dropped by the distance parser and does not count as a level error.

Temperature frame, 12 bytes:

| Byte | Value |
| --- | --- |
| 0 | `0xA5` |
| 1 | `0x02` |
| 2 | `4` |
| 3–10 | four big-endian int16 values, deci-°C |
| 11 | checksum of the previous bytes |

A missing sensor is `32767`. The four slots are hood, bottom water, pump head, outside air.

## Sensors

Each input is the divider in `Ntc.h`: 10 kΩ from 5 V to the pin, NTC from the pin to ground. The temperature curve is the DS18B20 fit from the Uno accuracy check. Wiring is in [`Ntc.md`](Ntc.md). An ADC reading below 8 or above 1016 means that sensor is missing.

A channel drops its first two samples, then waits until the reading has stayed within 0.5 °C for 120 seconds. Until that happens the slot is sent as missing. The boot hello still reports the sensor as connected, and the Mega does not start the winter cycle during this wait. After the wait, the live temperature is sent. An open or shorted input starts the wait over.

| Pin | Place |
| --- | --- |
| A0 | air under the hood, above the water |
| A1 | water about 15 cm above the tank floor |
| A2 | main-pump head, optional, next to the well tank |
| A3 | outside air, optional |
| A4, A5 | spare |

## Freeze schedule

Thresholds live in `Master/lib/DefrostSched.h`.

- Bottom water at or below **2.5 °C**: run soon. Water from the well depth is about 8 °C.
- Bottom water at or above about **6 °C**, hood above freezing, pump head above 1 °C: wait.
- Pump head at or below **1 °C**: run even if the tank water is warmer.
- Hood at or below **0 °C** while the bottom is cooling: cut the wait in half.

A run is 12 minutes, inside the 15 minute well overtime limit. The soonest next run is 15 minutes later. The longest wait is 6 hours.

While the pump is off, the Mega watches how fast the bottom water cools and uses that rate. Until a real rate exists it uses a starting heat loss of 5 W/m²K, then replaces it. The wait is the time until the bottom would reach 2.5 °C, minus 30 minutes.

## Tank

The body used for that estimate is **1.5 m × 1.0 m**, **1.0 m** high (about 1500 L full, the same body as the well tank). Depth comes from the ultrasonic level already read by the Mega: 20 cm is full, 110 cm is empty. Wetted area is the 1.5 m² top plus the side walls (perimeter 5 m times depth). A very low level is treated as 0.15 m so the estimate does not divide by an empty tank.

## Auto-defrost

Back from the home screen walks time (255), heat (254), last warning (253), then the WellWare screen (252). The screen is drawn only after a hello. It shows hood, bottom, and pump temperatures (`--` if that sensor is absent) and **Auto defrost** on or off.

OK toggles Auto. The value is stored at EEPROM address 6 (addresses 4 and 5 are the clock). A blank EEPROM reads as on. Auto does not overwrite the saved pumping mode. While the tank is in danger it temporarily runs this schedule; when the water is safe again (bottom at or above 6 °C, hood above 0 °C, pump head above 1 °C) the selected mode returns.

If Auto is on and the probe was seen but every reading is missing or impossible, the month decides: November through March run the 12 / 50 cycle, the other months do not. December–February is the house “winter” season in `Master/lib/Time.h`. The freeze fallback is the wider window.
