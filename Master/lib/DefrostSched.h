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
constexpr float FREEZE_C = 2.5f;
constexpr float SAFE_C = 6.0f;
constexpr float PUMP_HEAD_COLD_C = 1.0f;
constexpr float HOOD_COLD_C = 0.0f;
constexpr float START_U_W_M2K = 5.0f;
constexpr float WATER_SPECIFIC_HEAT = 4180.0f;
constexpr uint8_t RUN_MIN = 12;
constexpr uint16_t BREAK_SOON_MIN = 15;
constexpr uint16_t BREAK_MAX_MIN = 360;
constexpr float MARGIN_HOURS = 0.5f;
constexpr uint8_t FIXED_BREAK_MIN = 50;

struct Snap {
  bool present = false;
  bool bottomOk = false;
  bool hoodOk = false;
  bool pumpOk = false;
  float bottom = 0;
  float hood = 0;
  float pump = 0;
  bool haveRate = false;
  float coolCPerHour = 0; // positive when the bottom water is cooling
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
  const float area = (TANK_LEN_M * TANK_WID_M) +
                     (2.0f * (TANK_LEN_M + TANK_WID_M) * depthM);
  const float massKg = TANK_LEN_M * TANK_WID_M * depthM * 1000.0f;
  const float delta = waterC - airC;
  if (delta <= 0.0f || massKg < 1.0f)
    return 0.0f;
  const float watts = START_U_W_M2K * area * delta;
  return (watts / (massKg * WATER_SPECIFIC_HEAT)) * 3600.0f;
}

inline bool readingsUsable(const Snap &snap) {
  return snap.bottomOk || snap.hoodOk || snap.pumpOk;
}

inline bool danger(const Snap &snap) {
  if (!snap.present)
    return false;
  if (!readingsUsable(snap))
    return snap.seasonKnown && freezeSeason(snap.month);
  if (snap.bottomOk && snap.bottom <= FREEZE_C)
    return true;
  if (snap.pumpOk && snap.pump <= PUMP_HEAD_COLD_C)
    return true;
  if (snap.hoodOk && snap.hood <= HOOD_COLD_C && snap.bottomOk &&
      snap.bottom < SAFE_C && snap.haveRate && snap.coolCPerHour > 0.0f)
    return true;
  return false;
}

inline bool recovered(const Snap &snap) {
  if (!snap.present)
    return true;
  if (!readingsUsable(snap))
    return snap.seasonKnown && !freezeSeason(snap.month);
  const bool waterSafe = !snap.bottomOk || snap.bottom >= SAFE_C;
  const bool hoodSafe = !snap.hoodOk || snap.hood > HOOD_COLD_C;
  const bool pumpSafe = !snap.pumpOk || snap.pump > PUMP_HEAD_COLD_C;
  if (!snap.bottomOk)
    return hoodSafe && pumpSafe &&
           (!snap.seasonKnown || !freezeSeason(snap.month));
  return waterSafe && hoodSafe && pumpSafe;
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

inline Plan schedule(const Snap &snap, uint8_t wellSensorCm) {
  if (!snap.present)
    return fixedCycle(false);

  if (!readingsUsable(snap))
    return fixedCycle(snap.seasonKnown && freezeSeason(snap.month));

  if ((snap.bottomOk && snap.bottom <= FREEZE_C) ||
      (snap.pumpOk && snap.pump <= PUMP_HEAD_COLD_C))
    return soon();

  if (!snap.bottomOk) {
    if (snap.hoodOk && snap.hood <= HOOD_COLD_C)
      return soon();
    return fixedCycle(false);
  }

  const bool hoodSafe = !snap.hoodOk || snap.hood > HOOD_COLD_C;
  const bool pumpSafe = !snap.pumpOk || snap.pump > PUMP_HEAD_COLD_C;
  if (snap.bottom >= SAFE_C && hoodSafe && pumpSafe)
    return fixedCycle(false);

  float rate = snap.coolCPerHour;
  if (!snap.haveRate || rate < 0.0f) {
    const float air = snap.hoodOk ? snap.hood : 0.0f;
    rate = fallbackCoolCPerHour(snap.bottom, air, waterDepthM(wellSensorCm));
  }
  if (rate < 0.02f)
    return fixedCycle(true);

  float hours = (snap.bottom - FREEZE_C) / rate - MARGIN_HOURS;
  if (snap.hoodOk && snap.hood <= HOOD_COLD_C && snap.haveRate &&
      snap.coolCPerHour > 0.0f)
    hours *= 0.5f;
  if (hours < 0.0f)
    hours = 0.0f;

  Plan plan;
  plan.hold = false;
  plan.runtimeMin = RUN_MIN;
  plan.breakMin = clampBreak(hours * 60.0f);
  return plan;
}

} // namespace defrost

#endif
