# WellWare

WellWare is an ATmega8 with a 4.332 MHz clock on the well ultrasonic cable. It reads three NTC sensors and sends those temperatures to the Mega. The Mega uses them to decide when Defrost should run the well pump, so the well tank does not freeze. The well-water sensor rides a buoy on the surface, and it is the one that matters.

It is not the main-tank slave. That slave stays on pin 8 (power) and pin 10 (4800, inverted, one distance byte).

## Wiring

| | |
| --- | --- |
| Mega | `Serial3`, pin 14 TX, pin 15 RX |
| Speed | 9600, normal polarity, with the firmware built for the 4.332 MHz clock |
| WellWare UART | hardware USART (`PD0` RX, `PD1` TX) |
| Power | the probe has its own 5 V. Pin 15 is data, not power |

The ultrasonic module already answers `0x01`, `0x00`, and `0x55`. WellWare does not answer those. After every transmit it releases `PD1` (TX disabled, pin set to input) so the sensor can drive the Mega's RX. Two transmitters must not drive pin 15 at once.

## Clock and flashing

The clock this firmware is built for is 4.332 MHz. A passive crystal connects to XTAL1 (pin 9, PB6) and XTAL2 (pin 10, PB7). A powered oscillator module drives pin 9 only and leaves pin 10 open. `Serial.begin(9600)` and the delays follow `F_CPU`. Built for 4.332 MHz, double-speed mode uses divider 55, which is 9670 baud, 0.7% above the Mega's 9600. The stock board definition `arduino:avr:atmegang:cpu=atmega8` is 16 MHz. Flashed that way onto this chip, the UART runs at about 2600 and the Mega does not see the hello.

```bash
WellWare/bin/compile.sh
```

That script is the command above, with the clock fixed at 4.332 MHz and the hex written to `/tmp/wellware-4332`. `WellWare/bin/upload.sh` compiles the same way, then flashes through urboot on the CH340 (`urclock`, 9600). Pass `-p /dev/ttyUSB0` if the adapter is not the first USB-serial port. This is not the Uno ISP path below, and it is not the Mega's `bin/upload.sh`.

Program the chip over ISP from an Arduino Uno. Load the IDE example **ArduinoISP** onto the Uno first, then put a 10 µF capacitor from the Uno RESET pin to Uno GND so opening the port does not restart that sketch. Wire the Uno to the ATmega8, and a 10 kΩ resistor from ATmega8 pin 1 to 5 V:

| Uno | ATmega8 |
| --- | --- |
| 5 V | pin 7 and pin 20 |
| GND | pin 8 and pin 22 |
| pin 10 | pin 1, RESET |
| pin 11 | pin 17, MOSI |
| pin 12 | pin 18, MISO |
| pin 13 | pin 19, SCK |

A CH341A cannot do this job. avrdude's `ch341a` programmer only reaches an AVR clocked above 6.8 MHz. This crystal is 4 MHz, and a new chip is still on the internal 1 MHz oscillator, so the CH341A clock is too fast. Its socket is for a SPI flash chip, not this ATmega8.

Fit the 4 MHz crystal before programming. ISP uses the chip's own clock. A factory chip runs the internal 1 MHz oscillator and can be programmed with the crystal absent, but a chip that already has a bootloader almost always has crystal fuses, and with those fuses it has no clock until the crystal is connected. An existing bootloader does not provide that clock. With the crystal fitted, both cases program from the Uno.

This writes the 4 MHz build straight into the chip. It does not install a bootloader. Change the port if the Uno is not `/dev/ttyACM0`.

```bash
arduino-cli upload --fqbn arduino:avr:atmegang:cpu=atmega8 \
  -P arduinoasisp -p /dev/ttyACM0 \
  --input-dir /tmp/wellware-4mhz
```

A new ATmega8 leaves the factory on its internal 1 MHz oscillator and ignores the crystal. Set the fuses for the external crystal before expecting 9600. The crystal has to be connected first. Low fuse `0xDF` selects the external crystal (`CKSEL` 1111). High fuse `0xDB` leaves `CKOPT` unprogrammed, which is the 3–8 MHz crystal range this 4 MHz part uses, keeps ISP enabled, and starts the program at address 0. High fuse `0xCA` is the Arduino NG value: full-swing oscillator and a jump to a bootloader built for 16 MHz. Do not use it here.

```bash
avrdude -C ~/.arduino15/packages/arduino/tools/avrdude/8.0.0-arduino1/etc/avrdude.conf \
  -c stk500v1 -P /dev/ttyACM0 -b 19200 -p m8 \
  -U lfuse:w:0xdf:m -U hfuse:w:0xdb:m
```

## Boot hello

On startup WellWare sends one hello, then repeats it at 400 ms and 1200 ms, and releases TX after each one. The Mega's own `setup` spends about two seconds in the menu and a bit more on the heater and the display, so the Mega keeps `Serial3` open from `Read::begin` and drains the RX buffer for 6 seconds, or until the hello arrives. It does not send `0x01` during that wait.

Hello, 5 bytes:

| Byte | Value |
| --- | --- |
| 0 | `0xA5` (not `0xFF`, so it cannot be a distance frame) |
| 1 | `'H'` |
| 2 | `'I'` |
| 3 | connected mask, bit 0 = A0 water, bit 1 = A1 main pump, bit 2 = A2 outside |
| 4 | checksum, low 8 bits of the sum of the previous bytes |

A hello means the probe is present. The hello can finish before the Mega is listening. A parsed temperature frame also means the probe is present. Until a real temperature arrives, Defrost keeps the air-temperature rule (run the 12 min / 50 min cycle only while the RTC air is at or below 17 °C).

## Master ask schedule

The well distance command uses `Serial3` first. WellWare is asked with `0x02` only after that reply has been taken, or after the sensor stays silent. The temperature request does not go out on the same pass as `0x01`.

OK on the home screen, the screen that shows both tank levels, calls `Read::refreshReadings` in `Master/lib/Read.h`. That starts a new level measurement for both tanks, then asks WellWare once the well reply is in.

While that home screen is on, or a pump is running, the well is measured on the work interval: about every 12 s, or every 6 s when the main tank reading is under 22 cm. WellWare follows each of those samples, so it updates at that same pace. With the screen off and both pumps off, WellWare is asked only when a well reading is not due. If outside air is below 4 °C, or that channel has no reading yet, the ask is once an hour. At 4 °C and warmer it waits six hours, so a cold night is sampled more often than air that is out of danger. A failed ask still moves `wellWarePollMs`, so a miss does not retry on the next loop.

`ware.ok 1` still forces one ask. During the 6 s boot listen it asks immediately. After that it waits until the well line is free.

## Temperature reply

The well distance command goes out first. After that reply is taken, or the sensor stays silent, the Mega flushes pin 15 and sends `0x02`. It does not send `0x02` on the same pass as `0x01`. This ask continues when the boot hello was missed. WellWare drives TX, replies, and releases TX. A frame that starts with `0xA5` is dropped by the distance parser and does not count as a level error.

Temperature frame, 13 bytes. Each reading is a binary address and a big-endian int16 in deci-°C. The names are not sent.

| Byte | Value |
| --- | --- |
| 0 | `0xA5` |
| 1 | `0x02` |
| 2 | low nibble `3` (slot count). Bits 4..6 are the settle mask: bit 4 water, bit 5 main pump, bit 6 outside. All zero means the numbers are the early readings |
| 3 | address `0x00`, well water |
| 4–5 | well water, big-endian int16, deci-°C |
| 6 | address `0x01`, main pump |
| 7–8 | main pump, big-endian int16, deci-°C |
| 9 | address `0x02`, outside air |
| 10–11 | outside air, big-endian int16, deci-°C |
| 12 | checksum of the previous bytes |

A missing sensor is `32767`. The well-water sensor is the one that matters: it rides a buoy on the surface. A frame whose address bytes are not `0x00`, `0x01`, `0x02` in that order is dropped.

Pin 13 (PB5, DIP pin 19) drives an LED to ground through a resistor. The LED lights for about 80 ms when a byte arrives and when a hello or temperature frame is sent. `PD1` is released as soon as the frame has gone out; the LED does not hold the shared line.

## Sensors

Each input is the divider in `Ntc.h`: 10 kΩ from 5 V to the pin, NTC from the pin to ground. The temperature curve is the DS18B20 fit from the Uno accuracy check. Wiring is in [`Ntc.md`](Ntc.md). An ADC reading below 8 or above 1016 means that sensor is missing.

Readings are sent in this order: A0 well water, A1 main pump, A2 outside air. Each channel is shown as soon as it has a valid sample, so a sensor can be checked without waiting. The first ADC conversion after a channel change is discarded, because it still holds the previous pin. After the reading has stayed within 0.5 °C for 120 seconds the probe sends a smoothed value and sets that channel's settle bit. Until the bit is set the Mega shows the number and does not use it for defrost. Three open or shorted samples in a row clear the channel.

| Pin | Address | Place |
| --- | --- | --- |
| A0 | `0x00` | well water, on a buoy at the surface |
| A1 | `0x01` | main pump |
| A2 | `0x02` | outside air |
| A3, A4, A5 |  | spare |

## Freeze schedule

Thresholds live in `Master/lib/DefrostSched.h`.

- Moon Tides, 3h + Moon, 1-Hour, and 3-Hour keep their own breaks. They already move water, so 2–3 °C does not switch them to the 15 minute cycle.
- Idle / 3d is the inactivity case. With Auto on and the surface water below **2 °C**, that wait is replaced by 12 minutes on and 15 minutes off. At 2 °C and above, Idle keeps its three-day break.
- Choosing **Defrost** runs that same schedule directly. The sensor is on a buoy at the surface, and the tank freezes from the top down.
- Main pump below **1.5 °C**: do not start the main pump, from the schedule or from its button. Turning it off is still allowed. A missing pump sensor does not block the start.

A run is 12 minutes, inside the 15 minute well overtime limit. The next run is 15 minutes later, and only while the surface water stays below 2 °C.

While outside air is below 4 °C and the surface water is still at 2 °C or warmer, a normal well run stops at 30 cm (10 cm before the 20 cm full mark) and will not start again until the water drops below that. That leaves room for the freeze run. Once the surface water is below 2 °C, the pump uses the real 20 cm full mark again. A missing outside reading does not apply this early stop.

## Auto-defrost

Back from the home screen walks time (255), heat (254), WellWare (253), then the last warning (252). The WellWare screen is drawn after a hello or a temperature reply. The top row cycles about every 5 seconds through `TankWater: 00.1C`, `MainPump:  00.1C`, and `AirOutsid: 00.1C`. A missing sensor is `--`. The bottom row is **Auto defrost** on or off.

OK toggles Auto. The value is stored at EEPROM address 6 (addresses 4 and 5 are the clock). A blank EEPROM reads as on. Auto does not change a mode that is already pumping. It only shortens Idle / 3d while the surface water is below 2 °C.

If Auto is on and the probe was seen but every reading is missing or impossible, the month decides: November through March run the 12 / 50 cycle, the other months do not. December–February is the house “winter” season in `Master/lib/Time.h`. The freeze fallback is the wider window.
