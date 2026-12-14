#ifndef ModeInterface_h
#define ModeInterface_h

#include "Glob.h"
#include "Main.h"
#include "Read.h"
#include "DefrostSched.h"
#include "WellWareStore.h"
// Forward declarations to avoid circular dependencies

// Defines title len for LCD
#define MODE_TITLE_LEN 5
#define WORK_LEN 10
#define TARGET_RISE_CM 3 // Target rise in cm per pumping session

struct WellPoint {
  uint8_t work;
  uint8_t wait;
  uint8_t rise;
  bool flag = false; // Flag for calculate correction
  float correction = -1.0;
  uint8_t levelStart = 0;
  uint8_t levelStop = 0;
};

//
// Defines Mode interface structure.
class Mode {
protected:
  struct RunWell {
    uint8_t runtime;
    uint16_t breaktime;
  };

private:
  Read *read;
  Buzz *buzz;
  Time *time;

  RunWell runWell;

  struct WellState {
    bool on = false;
    uint8_t level = 0;
    unsigned long timer;
    unsigned long start;
    unsigned long stop;
    uint8_t mode = 0;
  };

  struct MainState {
    bool on = false;
    bool hasStopped = false;
    unsigned long lastStop = 0;
    unsigned long start = 0;
    bool overtimeArmed = false;
  };

  uint8_t workIndex = 0;
  WellPoint pumpBuffer[WORK_LEN];
  WellState wellState;
  MainState mainState;
  String warnMessage = "";
  bool warnWellFault = false;
  bool warnCold = false;
  bool warnPumpFreeze = false;
#ifdef OPT_DAYTIME_WELL
  bool warnDay = false;
#endif
#ifdef OPT_NIGHTTIME_WELL
  bool warnNight = false;
#endif

  unsigned long nextToOn = 0;
  unsigned long nextToOff = 0;

  const unsigned long timePrepareTurnOn = 10000;

protected:
  Data *modeMain;
  /**
   * Converts minutes to millis
   * @param minutes
   * @return
   */
  unsigned long calcMinutes(unsigned long minutes) {
    // UL ensures the result is treated as an unsigned long
    return minutes * 60 * 1000UL;
  }

  // Adds new entry wor buffer
  void startWorkPoint() {
    //
    // auto close work buffer
    if (isWorkPointAvailable()) {
      this->pointWorkResult();
      pumpBuffer[workIndex].flag = false;
      return;
    }
    wellState.start = millis();
    if (++workIndex >= WORK_LEN)
      workIndex = 0;
    pumpBuffer[workIndex].flag = true;
    pumpBuffer[workIndex].work = 0;
    pumpBuffer[workIndex].levelStart = read->getWellLevel();
  }

  bool isWorkPointAvailable() { return pumpBuffer[workIndex].flag; }

  /**
   * @brief  Fill with result data
   *
   * @param work
   * @param wait
   * @param rise
   */
  void pointWorkResult() {
    if (pumpBuffer[workIndex].flag) {
      pumpBuffer[workIndex].levelStop = read->getWellLevel();
      uint8_t startLevel = pumpBuffer[workIndex].levelStart;
      uint8_t endLevel = pumpBuffer[workIndex].levelStop;
      pumpBuffer[workIndex].rise =
          startLevel - endLevel; // Corrected: rise should be positive
      pumpBuffer[workIndex].correction =
          calculateCorrection(startLevel, endLevel);

      //
      // Close data entry
      pumpBuffer[workIndex].flag = false;
      dbg(F("[CTRL] Work result pointed:"));
      dbgLn(pumpBuffer[workIndex].correction);
    } else {
      // Display warn
      dbgLn(F("[ERROR] Result Pump buffer overflow!"));
    }
  }
  /**
   * @brief Work time for the pump
   *
   * @param msWork
   */
  void pointWorkTime(unsigned long msWork) {
    if (pumpBuffer[workIndex].flag) {
      pumpBuffer[workIndex].work = this->calcMinutes(msWork);
    } else {
      // Display warn
      dbgLn(F("[ERROR] WorkTime Pump buffer overflow!"));
    }
  }
  /**
   * @brief Wait time for the pump
   *
   * @param msWait
   */
  void pointWaitTime(unsigned long msWait) {
    if (pumpBuffer[workIndex].flag) {
      pumpBuffer[workIndex].wait = this->calcMinutes(msWait);
    } else {
      // Display warn
      dbgLn(F("[ERROR] WaitTime Pump buffer overflow!"));
    }
  }

  WellState getWellState() { return wellState; }
  /**
   * Pumping well amplitude
   * @param workMin
   * @param stopMin
   */
  void pumpWell(uint8_t workMin, uint16_t stopMin) {

    unsigned long msTimeToOff = this->calcMinutes(workMin);
    unsigned long msTimeToOn = this->calcMinutes(stopMin);

    if (!ctrlWell.isOn() && read->isWellReady())
      wellTopOff::state.observeFull(read->getWellLevel(), LevelSensorWellMax);

    this->nextToOff = msTimeToOff;
    this->nextToOn = msTimeToOn;

    if (cmd.show(F("dump:off"))) {
      Serial.print(F("Stop min: "));
      Serial.print(stopMin);
      Serial.print(F(" ms: "));
      Serial.println(msTimeToOn);
    }
    //
    // Reset the clock when pump is manually run
    if (ctrlWell.isOn() != wellState.on) {
      wellState.on = ctrlWell.isOn();
      wellState.start = wellState.timer = millis();

      this->startWorkPoint();
    }

    //
    // Outside air under 4 °C: end a normal run 10 cm before full so a
    // later freeze run still has room. Once the surface water is already
    // freezing, keep the real full mark.
    const bool coldHeadroom = read->isWellReady() && !read->ignoreWellLevel() &&
                              read->outsideBelowGap() &&
                              !read->wellWaterFreezing();
    const uint8_t fullAt =
        coldHeadroom ? static_cast<uint8_t>(LevelSensorWellMax + WellColdHeadroomCm)
                     : LevelSensorWellMax;
    const bool coldStop =
        coldHeadroom && read->getWellLevel() <= fullAt;

    // Turn pump OFF by timeout of mode, or early while the air is cold.
    if (ctrlWell.isOn() && (getWellTimer() >= msTimeToOff || coldStop)) {
      ctrlWell.setOn(false);
      wellState.stop = wellState.timer = millis();
      wellTopOff::state.completeRun();

      dbg(F("[CTRL] well to OFF"));
      dbgLn();
      this->pointWorkTime(wellState.stop - wellState.start);
      read->stopWorkRead();
    }

    //
    // Calculate final for work point
    if (isWorkPointAvailable() && !ctrlWell.isOn() && spanLg.active()) {
      this->pointWorkResult();
    }

    //
    // Ignore next code when tank is full. A dead sensor reads as full;
    // the time-screen bypass skips that gate for this boot.
    if (!ctrlWell.isOn() && !read->ignoreWellLevel() &&
        fullAt >= read->getWellLevel() &&
        !(fullAt == LevelSensorWellMax && wellTopOff::state.allowsRun())) {
      return;
    }

    if (ctrlWell.isFailure()) {
      this->warnEdge(this->warnWellFault, true, F("WELL pump FAULT"));
      if (spanLg.active())
        dbgLn(F("[CTRL] /Well/ has failure!"));
      return;
    }
    this->warnEdge(this->warnWellFault, false, F("WELL pump FAULT"));
    //
    // Data is not ready, brake the function
    if (!ctrlWell.isOn() && !read->ignoreWellLevel() &&
        read->getWellLevel() < LevelSensorBareMax(LevelSensorWellMax)) {
      return;
    }

    if (isWarnStop())
      return;

    //
    // Prepare, read levels before start
    if (!ctrlWell.isOn() &&
        (getWellTimer() >= (msTimeToOn - timePrepareTurnOn))) {
      if (spanLg.active()) {
        read->startWorkRead();
        buzz->alarm();
        dbg(F("[CTRL] Well prepare"));
        dbgLn();
      }
    }

    //
    // Turn the pump on
    if (!ctrlMain.isOn() && !ctrlWell.isOn() &&
        (getWellTimer() >= msTimeToOn)) {

      startWorkPoint();
      dbg(F("[CTRL] Well to ON"));
      dbgLn();

      ctrlWell.setOn(true);
    }
  }

  /**
   * Starts the pump for main tank.
   */
  void pumpMain() {

    uint8_t main = read->getMainLevel();

    if (ctrlMain.isFailure()) {
      if (spanLg.active())
        dbgLn(F("[CTRL] /Main/ has failure!"));
      return;
    }

    if (!ctrlMain.isOn() && !ctrlWell.isOn() && read->atNorm()) {
      if (this->mainIsColdBlocked()) {
        this->warnEdge(this->warnCold, true, F("Too cold to run!"));
        return;
      }
      if (defrost::mainPumpStartBlocked(read->wellWareSnap())) {
        this->warnEdge(this->warnPumpFreeze, true, F("Pump too cold!  "));
        return;
      }

      read->startWorkRead();

      wellTopOff::state.resetOnMainStart();

      dbg(F("[CTRL] /Main/ at level "));
      dbg(main);
      dbg(F("cm turn ON"));
      dbgLn();

      ctrlMain.setOn(true);
      this->mainState.on = true;
    }
  }

  /**
   * Monitors the levels and turn off on Low or Full tank state
   */
  void handleMainStop() {
    uint8_t levelMain = read->getMainLevel();
    uint8_t levelWell = read->getWellLevel();

    // MAIN
    // Stop Main when Main is full
    if (ctrlMain.isOn() && LevelSensorMainMax >= levelMain) {
      ctrlMain.setOn(false);
      ctrlMain.terminate();

      setWarn(F(" TOP tank FULL! "));
      dbgLn(F("CTRL /Main/ turn off  /TOP FULL/"));

      read->stopWorkRead();
    }
    // MAIN
    // Stop when well is empty
    if (ctrlMain.isOn() && LevelSensorStopWell <= levelWell) {
      ctrlMain.setOn(false);
      ctrlMain.terminate();

      setWarn(F(" WELL tank VOID!"));
      dbgLn(F("CTRL /Main/ turn off /Well empty/"));

      read->stopWorkRead();
    }

#ifdef OPT_MAIN_OVERTIME
    // Handle main pump overtime
    if (ctrlMain.isOn()) {
      if (!mainState.overtimeArmed) {
        mainState.start = millis();
        mainState.overtimeArmed = true;
      } else if (overtime::mainExceeded(millis() - mainState.start)) {
        ctrlMain.setOn(false);
        ctrlMain.failure();
        mainState.start = 0;
        mainState.overtimeArmed = false;
        setWarn(F("Main overtime!  "));
        dbgLn(F("Warning: STOP /main/ Overtime work detected!"));
      }
    } else {
      mainState.start = 0;
      mainState.overtimeArmed = false;
    }
#endif
  }

  //
  // Shortcut/helper functions
  //

protected:
//
// Resolve working hours
#if defined(OPT_DAYTIME_WELL)
  const uint8_t workHours = 12;
#else
  const uint8_t workHours = 24;
#endif

  bool isWarnStop() {

    //
    // Check well for daytime
#ifdef OPT_DAYTIME_WELL
    if (!time->isDaytime()) {
      this->warnEdge(this->warnDay, true, F("Not a daytime!  "));
      return true;
    }
    this->warnEdge(this->warnDay, false, F("Not a daytime!  "));
#endif
    //
    // Check well for nighttime, not ready.
#ifdef OPT_NIGHTTIME_WELL
    if (time->isDaytime()) {
      this->warnEdge(this->warnNight, true, F("Not a nighttime!"));
      return true;
    }
    this->warnEdge(this->warnNight, false, F("Not a nighttime!"));
#endif

    return false; // default state of the function
  }

  /**
   * Air is below OPT_PROTECT_COLD and the main pump has been idle long
   * enough that the head is no longer warm. First 2 hours after boot
   * (no stop recorded yet) are treated as still warm.
   */
  bool mainIsColdBlocked() {
#ifdef OPT_PROTECT_COLD
    if (this->time == nullptr || !this->time->isConn())
      return false;
    if (this->time->getTemp() >= OPT_PROTECT_COLD)
      return false;

    const unsigned long idle = this->mainState.hasStopped
                                   ? (millis() - this->mainState.lastStop)
                                   : millis();
    return idle > 7200000UL;
#else
    return false;
#endif
  }

  /**
   * Announces a warning once while `active` stays true, and arms again
   * after it clears. One-shot events keep using setWarn().
   */
  void warnEdge(bool &held, bool active, const __FlashStringHelper *msg) {
    if (!active) {
      held = false;
      return;
    }
    if (held)
      return;
    held = true;
    this->setWarn(msg);
  }

  void trackMainRun() {
    const bool on = ctrlMain.isOn();
    if (this->mainState.on && !on) {
      this->mainState.lastStop = millis();
      this->mainState.hasStopped = true;
    }
    this->mainState.on = on;
  }

  void setWarn(const __FlashStringHelper *msg) {
    this->warnMessage = String(msg);
  }

  float clamp(float val, float minVal, float maxVal) {
    if (val < minVal)
      return minVal;
    if (val > maxVal)
      return maxVal;
    return val;
  }

  bool hasValidHistory() {
    for (uint8_t i = 0; i < WORK_LEN; i++) {
      if (pumpBuffer[i].correction > 0.0 && pumpBuffer[i].correction != 1.0) {
        return true;
      }
    }
    return false;
  }

  float calculateAverageCorrection() {
    float totalCorrection = 0.0;
    uint8_t count = 0;

    for (uint8_t i = 0; i < WORK_LEN; i++) {
      if (!pumpBuffer[i].flag && pumpBuffer[i].correction != -1.0) {
        totalCorrection += pumpBuffer[i].correction;
        count++;
      }
    }

    if (count == 0)
      return 1.0; // No data, return neutral correction

    return totalCorrection / (float)count;
  }

  // Calculates how much the time should change based on actual performance
  // Returns a multiplier (e.g., 1.1 if pump is slow, 0.9 if pump is too fast)
  float calculateCorrection(uint8_t startLevel, uint8_t endLevel) {
    int8_t actualRise = (int8_t)startLevel - (int8_t)endLevel;
    if (actualRise <= 0)
      return 1.0;
    float rawCorrection = (float)TARGET_RISE_CM / (float)actualRise;
    return clamp(rawCorrection, 0.5, 1.5);
  }

  /**
   * @brief Returns the last correction value
   *
   * @return float The last correction value, or 1.0 if no data
   */
  float calculateLastCorrection() {
    for (int8_t i = WORK_LEN - 1; i >= 0; i--) {
      if (!pumpBuffer[i].flag && pumpBuffer[i].correction > 0) {
        return pumpBuffer[i].correction;
      }
    }
    return 1.0; // No data, return neutral correction
  }

  float fetchWeightedCorrection() {
    float avg = calculateAverageCorrection(); // Твоята функция за средно
    float last = calculateLastCorrection(); // Твоята функция за последно

    // Ако нямаме история, връщаме последното
    if (avg == 1.0)
      return last;

    // Комбинираме ги за по-голяма стабилност
    float driftCorrection = (avg * 0.7) + (last * 0.3);

    if (driftCorrection < 0.5)
      driftCorrection = 0.5;
    if (driftCorrection > 1.5)
      driftCorrection = 1.5;

    return driftCorrection;
  }

  /**
   * @brief Fetch the last rise value
   *
   * @return uint8_t
   */
  uint8_t fetchLastRise() {
    for (int8_t i = WORK_LEN - 1; i >= 0; i--) {
      if (!pumpBuffer[i].flag && pumpBuffer[i].rise != 0) {
        return pumpBuffer[i].rise;
      }
    }
    return 0; // No data
  }

  /**
   * @brief Fetch average rise value
   *
   * @return uint8_t
   */
  uint8_t fetchAverageRise() {
    uint8_t totalRise = 0;
    uint8_t count = 0;

    for (uint8_t i = 0; i < WORK_LEN; i++) {
      if (!pumpBuffer[i].flag && pumpBuffer[i].rise != 0) {
        totalRise += pumpBuffer[i].rise;
        count++;
      }
    }

    if (count == 0)
      return 0; // No data

    return totalRise / count;
  }

  uint8_t fetchRise(uint8_t defaultRise = 3) {
    uint8_t rise;
    rise = this->fetchAverageRise();
    if (rise > 0)
      return rise;

    rise = this->fetchLastRise();
    if (rise > 0)
      return rise;

    return defaultRise;
  }

  WellPoint fetchEfficiencyPoint() {
    float best = 0;
    uint8_t index = 0;
    for (uint8_t i = 0; i < WORK_LEN; i++) {
      if (!pumpBuffer[i].flag && pumpBuffer[i].work > 0) {
        float eff = (float)pumpBuffer[i].rise;
        if (eff > best) {
          best = eff;
          index = i;
        }
      }
    }
    return pumpBuffer[index];
  }

  /**
   * @brief Get the Well Volume object
   *
   * @param tankLevel
   * @return uint8_t
   */
  uint8_t getWellVolume(uint8_t tankLevel) {
    // also need to be used LevelSensorMainMax
    return tankLevel - LevelSensorWellMax;
  }
  /**
   * @brief Get the Main Volume object
   *
   * @param tankLevel
   * @return uint8_t
   */
  uint8_t getMainVolume(uint8_t tankLevel) {
    // also need to be used LevelSensorMainMax
    return tankLevel - LevelSensorMainMax;
  }

  // Idle sits for days. Pumping modes keep their own break: 2–3 °C is
  // not a reason to replace them. WellWare.md.
  virtual bool defrostWhenIdle() const { return false; }

  virtual RunWell well(Read *read) = 0;

  virtual mainTank::Intent mainTransfer(Read *read) {
    (void)read;
    return mainTank::Intent::Default;
  }

  virtual bool main(Read *read) {
    if (modeMain->value() == 0)
      return false;

    if (!mainTank::hasStableMain())
      return false;

    const uint8_t levelMain = mainTank::stabilizedMain();
    const uint8_t levelWell = read->getWellLevel();

    mainTank::ClockNow now{};
    const bool rtcOk = time != nullptr && time->isConn();
    if (rtcOk) {
      const DateTime dt = time->now();
      now.year = dt.year();
      now.month = dt.month();
      now.day = dt.day();
      now.hour = (uint8_t)dt.hour();
      now.minute = (uint8_t)dt.minute();
    }

    return mainTank::shouldStartMain(
        this->mainTransfer(read), rtcOk, now, {levelMain, levelWell},
        mainTank::checkpointState, modeMain->value());
  }

  virtual void listen(){};

  virtual bool cutoff() { return false; }

public:
  Time *getTime() const { return time; }

  void init(Read *rd, Buzz *bz, Data *mdM, Time *tm) {
    read = rd, buzz = bz, modeMain = mdM, time = tm;

    runWell = RunWell{10, 5760}; // 4 days inactivity MAX!
    // Fresh break countdown when entering this mode; keep mid-run timing if
    // the well pump is already on (manual or carry-over from another mode).
    if (!ctrlWell.isOn()) {
      wellState.on = false;
      wellState.timer = millis();
    } else {
      wellState.on = true;
    }
  }

  void exec() {

    this->listen();

    if (spanLg.active()) {
      ctrlMain.clearTerminate();
      ctrlWell.clearTerminate();
    }

    if (!ctrlWell.isOn()) {
      if (spanLg.active()) {
        runWell = this->well(read);
        // Only an idle mode yields to the freeze cycle, and only while
        // the surface water is below 2 °C. WellWare.md.
        if (this->defrostWhenIdle() && wellStore::autoOn()) {
          const defrost::Snap snap = read->wellWareSnap();
          if (snap.present && snap.waterOk && snap.water < defrost::FREEZE_C &&
              runWell.breaktime > defrost::BREAK_SOON_MIN) {
            runWell = RunWell{defrost::RUN_MIN, defrost::BREAK_SOON_MIN};
          }
        }
      }
    }
    if (runWell.runtime > 0 && runWell.breaktime > 0)
      this->pumpWell(runWell.runtime, runWell.breaktime);

    if (!this->mainIsColdBlocked())
      this->warnEdge(this->warnCold, false, F("Too cold to run!"));
    if (!defrost::mainPumpStartBlocked(read->wellWareSnap()))
      this->warnEdge(this->warnPumpFreeze, false, F("Pump too cold!  "));

    if (!ctrlMain.isOn()) {
      if (this->main(read))
        this->pumpMain();
    }

    this->handleMainStop();

    if (cutoff()) {
      ctrlMain.setOn(false);
      ctrlWell.setOn(false);
      dbgLn(F("[CTRL] CUT OFF both pumps!"));
    }

    this->trackMainRun();
  }
  // Return flash string helper so implementations can return F("...")
  virtual const __FlashStringHelper *title() = 0;

  void debug() {
    int testMode = 0;
    if (cmd.set(F("mode:test"), testMode, F("Set mode to TEST"))) {

      pumpBuffer[0].flag = false; // Clear buffer
      pumpBuffer[0].levelStart = 90;
      pumpBuffer[0].levelStop = 83;
      pumpBuffer[0].rise = 7;
      pumpBuffer[0].wait = 180;
      pumpBuffer[0].work = 20;
      float correction = calculateCorrection(90, 83);
      pumpBuffer[0].correction = correction;
      dbgLn(F("Mode set to TEST"));
    }

    if (cmd.show(F("mode:test"), F("Shows work timer to next ON state.")))
      cmd.print(F("Internal correction"), pumpBuffer[0].correction);
  }
  /**
   * Gets title limited by length
   */
  const char *getTitle() {
    static char buffer[MODE_TITLE_LEN + 1];
    // Prefill with spaces so the LCD line is cleared/padded
    memset(buffer, ' ', MODE_TITLE_LEN);
    const __FlashStringHelper *flash = title();
    strncpy_P(buffer, (PGM_P)flash, MODE_TITLE_LEN);

    buffer[MODE_TITLE_LEN] = '\0';
    return buffer;
  }

  // Returns the flash-resident title directly. Callers that accept
  // __FlashStringHelper* (e.g., lcd.print) can use this to avoid copying.
  const __FlashStringHelper *getTitleFlash() { return title(); }

  unsigned long getWellTimer() { return millis() - wellState.timer; }
  unsigned long getWellStartTimer() { return millis() - wellState.start; }
  /**
   * @brief Gets next timer ON action for display
   */
  unsigned long getNextOn() {
    if (!wellState.on) {
      const unsigned long elapsed = getWellTimer();
      return (elapsed >= this->nextToOn) ? 0UL : (this->nextToOn - elapsed);
    }

    return this->nextToOn;
  }

  /**
   * @brief Gets next timer OFF action for display
   */
  unsigned long getNextOff() {
    if (wellState.on) {
      const unsigned long elapsed = getWellTimer();
      return (elapsed >= this->nextToOff) ? 0UL : (this->nextToOff - elapsed);
    }

    return this->nextToOff;
  }

  String getWarnMessage() {
    if (this->warnMessage.length() > 0) {
      String msg = this->warnMessage;
      this->warnMessage = "";
      return msg;
    }

    return this->warnMessage;
  }
};

#endif