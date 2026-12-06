#ifndef DefrostSched_h
#define DefrostSched_h

// Freeze schedule for the well tank. Rules and tank body: WellWare/WellWare.md

#include <stdint.h>

namespace defrost {

constexpr float TANK_LEN_M = 1.5f;
constexpr float TANK_WID_M = 1.0f;
constexpr float TANK_HEIGHT_M = 1.0f;
// Match Glob.h LevelSensorWellMax / LevelSensorWellMin (distance, cm).
constexpr uint8_t SENSOR_FULL_CM = 20;
constexpr uint8_t SENSOR_EMPTY_CM = 110;
// The water sensor rides a buoy on the surface. Ice starts there, so a
// run begins when that water is below 2 °C.
constexpr float FREEZE_C = 2.0f;
constexpr float SAFE_C = 6.0f;
constexpr float MAIN_PUMP_COLD_C = 1.0f;
// Below this, the main pump stays off. The sensor is on the pump.
constexpr float MAIN_PUMP_NO_START_C = 1.5f;
constexpr float OUTSIDE_COLD_C = 0.0f;
constexpr float START_U_W_M2K = 5.0f;
constexpr float WATER_SPECIFIC_HEAT = 4180.0f;
constexpr uint8_t RUN_MIN = 12;
constexpr uint16_t BREAK_SOON_MIN = 15;
constexpr uint16_t BREAK_MAX_MIN = 360;
constexpr float MARGIN_HOURS = 0.5f;
constexpr uint8_t FIXED_BREAK_MIN = 50;

struct Snap {
  bool present = false;
  bool waterOk = false;
  bool outsideOk = false;
  bool mainPumpOk = false;
  float water = 0;
  float outside = 0;
  float mainPump = 0;
  bool haveRate = false;
  float coolCPerHour = 0; // positive when the well water is cooling
  bool seasonKnown = false;
  uint8_t month = 0;
};

struct Plan {
  bool hold = true;
  uint8_t runtimeMin = 0;
  uint16_t breakMin = 0;
};

inline bool freezeSeason(uint8_t month) {
  return month == 11 || month == 12 || month == 1 || month == 2 || month == 3;
}

inline float waterDepthM(uint8_t sensorCm) {
  if (sensorCm <= SENSOR_FULL_CM)
    return TANK_HEIGHT_M;
  if (sensorCm >= SENSOR_EMPTY_CM)
    return 0.0f;
  const float span = static_cast<float>(SENSOR_EMPTY_CM - SENSOR_FULL_CM);
  const float dropped = static_cast<float>(sensorCm - SENSOR_FULL_CM);
  return TANK_HEIGHT_M * (1.0f - dropped / span);
}

inline float fallbackCoolCPerHour(float waterC, float airC, float depthM) {
  if (depthM < 0.15f)
    depthM = 0.15f;
  const float area =
      (TANK_LEN_M * TANK_WID_M) + (2.0f * (TANK_LEN_M + TANK_WID_M) * depthM);
  const float massKg = TANK_LEN_M * TANK_WID_M * depthM * 1000.0f;
  const float delta = waterC - airC;
  if (delta <= 0.0f || massKg < 1.0f)
    return 0.0f;
  const float watts = START_U_W_M2K * area * delta;
  return (watts / (massKg * WATER_SPECIFIC_HEAT)) * 3600.0f;
}

inline bool mainPumpStartBlocked(const Snap &snap) {
  return snap.mainPumpOk && snap.mainPump < MAIN_PUMP_NO_START_C;
}

inline bool readingsUsable(const Snap &snap) {
  return snap.waterOk || snap.outsideOk || snap.mainPumpOk;
}

inline bool danger(const Snap &snap) {
  if (!snap.present)
    return false;
  if (!readingsUsable(snap))
    return snap.seasonKnown && freezeSeason(snap.month);
  return snap.waterOk && snap.water < FREEZE_C;
}

inline bool recovered(const Snap &snap) {
  if (!snap.present)
    return true;
  if (!readingsUsable(snap))
    return snap.seasonKnown && !freezeSeason(snap.month);
  return !snap.waterOk || snap.water >= FREEZE_C;
}

inline bool updateHold(const Snap &snap, bool &held) {
  if (danger(snap))
    held = true;
  else if (recovered(snap))
    held = false;
  return held;
}

inline bool autoHold(const Snap &snap) {
  static bool held = false;
  return updateHold(snap, held);
}

inline Plan fixedCycle(bool run) {
  Plan plan;
  if (!run)
    return plan;
  plan.hold = false;
  plan.runtimeMin = RUN_MIN;
  plan.breakMin = FIXED_BREAK_MIN;
  return plan;
}

inline Plan soon() {
  Plan plan;
  plan.hold = false;
  plan.runtimeMin = RUN_MIN;
  plan.breakMin = BREAK_SOON_MIN;
  return plan;
}

inline uint16_t clampBreak(float minutes) {
  if (minutes < static_cast<float>(BREAK_SOON_MIN))
    return BREAK_SOON_MIN;
  if (minutes > static_cast<float>(BREAK_MAX_MIN))
    return BREAK_MAX_MIN;
  return static_cast<uint16_t>(minutes);
}

// 12 min on and 15 min off only while the surface water is below 2 °C.
// At 2 °C and above the selected mode keeps its own break.
inline Plan schedule(const Snap &snap, uint8_t wellSensorCm) {
  (void)wellSensorCm;
  if (!snap.present)
    return fixedCycle(false);

  if (!readingsUsable(snap))
    return fixedCycle(snap.seasonKnown && freezeSeason(snap.month));

  if (snap.waterOk && snap.water < FREEZE_C)
    return soon();

  return fixedCycle(false);
}

} // namespace defrost

#endif
