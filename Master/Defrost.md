# Cold gap and defrost

Change these together. The idle temperature poll, the early well stop, and the freeze run share one outside-air gap and one surface-water freeze point. A change to either number has to update every row that uses it.

Sensor distance grows as the water drops. **20 cm is full.** A larger reading is a lower waterline.

## Outside air gap — 4 °C

`Read::outsideBelowGap()` in `lib/Read.h`. A missing outside sample is **not** cold for the pump stop. It **is** treated as cold for the idle poll, so the first reading is not delayed six hours.

| Outside air | Screen on, or a pump running | Screen off, no work reads |
|-------------|------------------------------|---------------------------|
| Below 4 °C | Ask WellWare after each well-level sample (about 12 s, or 6 s when the main tank is under 22 cm) | Once an hour |
| 4 °C or warmer | Same, after each well-level sample | Every six hours |
| Outside missing | Same, after each well-level sample | Once an hour |

The six-hour wait is safe only while the air is at or above this gap. Do not lengthen it without raising the gap, and do not lower the gap without shortening the wait.

## Early well stop — 10 cm of room

`WellColdHeadroomCm` in `lib/Glob.h`, applied in `Mode::pumpWell` (`lib/Mode.h`).

While outside air is **below 4 °C** and the surface water is **still at 2 °C or warmer**, a normal well run stops at **30 cm** (20 + 10) and does not start again until the water drops below that. That leaves room for the freeze run.

This early stop does **not** apply when:

- the outside reading is missing
- the surface water is already below 2 °C (the freeze run uses the real 20 cm full mark)
- the time-screen well-level bypass is on for this boot (`Read::ignoreWellLevel()`)

## Freeze run — surface water below 2 °C

`FREEZE_C` in `lib/DefrostSched.h`. The pump starts from the **surface water**, not from the 4 °C air gap. The live threshold is **2 °C**, not 1 °C.

| Case | What runs |
|------|-----------|
| Idle / 3d, Auto on, water below 2 °C | 12 min on, 15 min off, until the water is back at 2 °C or warmer |
| Defrost mode selected, probe present | The same schedule |
| Water at 2 °C or warmer | The selected mode keeps its own break. Moon Tides, 3h + Moon, 1-Hour, and 3-Hour are not replaced |
| Probe absent | Defrost mode falls back to the RTC air rule (`OPT_PROTECT_COLD` + `OPT_DEFROST_ABOVE_C`) |

Auto is EEPROM address 6. A blank EEPROM reads as on. Auto only shortens Idle / 3d. It does not replace a mode that is already pumping.

Main pump: a WellWare reading below **1.5 °C** (`MAIN_PUMP_NO_START_C`) blocks every start, including the button. The 14 °C RTC air rule (`OPT_PROTECT_COLD`) blocks only an automatic main start.

## Where the numbers live

| Number | Symbol | File |
|--------|--------|------|
| 4 °C air gap | `outsideBelowGap()` / `idleWellWareMs()` | `lib/Read.h` |
| 6 h warm idle / 1 h cold idle | `idleWellWareMs()` | `lib/Read.h` |
| 10 cm headroom, stop at 30 cm | `WellColdHeadroomCm`, `LevelSensorWellMax` | `lib/Glob.h`, `lib/Mode.h` |
| 2 °C surface freeze | `FREEZE_C` | `lib/DefrostSched.h` |
| 12 min / 15 min freeze cycle | `RUN_MIN`, `BREAK_SOON_MIN` | `lib/DefrostSched.h` |
| 1.5 °C main-pump block | `MAIN_PUMP_NO_START_C` | `lib/DefrostSched.h` |

Probe wiring, the UART ask, and the frame layout stay in `WellWare/WellWare.md`.
