#ifndef WellWare_Ntc_h
#define WellWare_Ntc_h

// 10 kΩ from 5 V to the pin, NTC to ground.
// The curve is the DS18B20 fit from the Uno accuracy check.
// Wiring: WellWare/Ntc.md. Keep this file identical to its twin.

#include "WellWareProto.h"

#if defined(__AVR__)
#include <math.h>
#else
#include <cmath>
#endif

namespace wellware {

constexpr int NTC_DIVIDER_OHM = 10000;
constexpr float NTC_VCC = 5.0f;

struct NtcPoint {
  float ohms;
  float celsius;
};

// Settled checks: 4819 Ω = 23.0 °C, 6332 Ω = 20.7 °C,
// 9980 Ω = 7.0 °C, 12456 Ω = 2.7 °C.
constexpr NtcPoint NTC_POINTS[] = {
    {4819.0f, 23.0f},
    {6332.0f, 20.7f},
    {9980.0f, 7.0f},
    {12456.0f, 2.7f},
};
constexpr uint8_t NTC_POINT_COUNT =
    sizeof(NTC_POINTS) / sizeof(NTC_POINTS[0]);

inline bool ntcRawMissing(int raw) { return raw < 8 || raw > 1016; }

inline float ntcOhms(int raw) {
  const float volts = (static_cast<float>(raw) / 1024.0f) * NTC_VCC;
  return (static_cast<float>(NTC_DIVIDER_OHM) * volts) / (NTC_VCC - volts);
}

// Hotter than the 23 °C point. The 20.7–23 °C segment is too short to
// extend, so this side uses beta 3985, which fits the cold DS18B20
// checks and the original B25/85 of this part.
constexpr float NTC_HOT_BETA = 3985.0f;

// Straight 1/T line between the neighbouring points. Colder than the
// last point, the nearest pair's slope continues. Hotter than 23 °C,
// beta 3985 continues from that point.
inline float ntcFromOhms(float resistance) {
  if (resistance < NTC_POINTS[0].ohms) {
    const float tRef = NTC_POINTS[0].celsius + 273.15f;
    const float inv = (1.0f / tRef) +
                      logf(resistance / NTC_POINTS[0].ohms) / NTC_HOT_BETA;
    return (1.0f / inv) - 273.15f;
  }
  uint8_t hi = 1;
  while (hi + 1 < NTC_POINT_COUNT && resistance > NTC_POINTS[hi].ohms)
    ++hi;
  const float tLo = NTC_POINTS[hi - 1].celsius + 273.15f;
  const float tHi = NTC_POINTS[hi].celsius + 273.15f;
  const float frac = logf(resistance / NTC_POINTS[hi - 1].ohms) /
                     logf(NTC_POINTS[hi].ohms / NTC_POINTS[hi - 1].ohms);
  const float inv = (1.0f / tLo) + ((1.0f / tHi) - (1.0f / tLo)) * frac;
  return (1.0f / inv) - 273.15f;
}

inline float ntcCelsius(int raw) {
  if (ntcRawMissing(raw))
    return 0.0f;
  return ntcFromOhms(ntcOhms(raw));
}

inline int16_t ntcDeci(int raw) {
  if (ntcRawMissing(raw))
    return TEMP_MISSING;
  const float celsius = ntcCelsius(raw);
  const int scaled =
      static_cast<int>(celsius * 10.0f + (celsius >= 0.0f ? 0.5f : -0.5f));
  if (scaled < -400 || scaled > 1000)
    return TEMP_MISSING;
  return static_cast<int16_t>(scaled);
}

} // namespace wellware

#endif
