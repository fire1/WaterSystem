#ifndef WellWare_Ntc_h
#define WellWare_Ntc_h

// 10 kΩ NTC, 5 kΩ divider, same Steinhart–Hart fit as Master/lib/Heat.h.
// Placement and the open-circuit rule: WellWare/WellWare.md

#include "Proto.h"

#if defined(__AVR__)
#include <math.h>
#else
#include <cmath>
#endif

namespace wellware {

constexpr int NTC_DIVIDER_OHM = 5000;
constexpr float NTC_VCC = 5.0f;
constexpr float NTC_A = 1.11492089e-3f;
constexpr float NTC_B = 2.372075385e-4f;
constexpr float NTC_C = 6.954079529e-8f;
constexpr float NTC_K = 2.5f;

inline bool ntcRawMissing(int raw) { return raw < 8 || raw > 1016; }

inline float ntcCelsius(int raw) {
  if (ntcRawMissing(raw))
    return 0.0f;
  const float volts = (static_cast<float>(raw) / 1024.0f) * NTC_VCC;
  const float resistance =
      (static_cast<float>(NTC_DIVIDER_OHM) * volts) / (NTC_VCC - volts);
  const float logR = logf(resistance);
  const float kelvin =
      1.0f / (NTC_A + NTC_B * logR + NTC_C * logR * logR * logR);
  const float corrected = kelvin - (volts * volts) / (NTC_K * resistance) * 1000.0f;
  return (corrected - 273.15f) - 10.0f;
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
