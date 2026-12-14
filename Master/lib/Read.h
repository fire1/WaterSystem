#include <stdint.h>

#ifndef Read_h
#define Read_h

#include "Glob.h"
#include "Main.h"
#include "SensorProto.h"
#include "DefrostSched.h"
#include "WellWareProto.h"

volatile unsigned long startTime;
volatile unsigned long endTime;
volatile bool echoReceived = false;

class Read {

private:
  SoftwareSerial com;
  AsyncDelay timerIdle;
  AsyncDelay timerWork;
  AsyncDelay powerMain;

  //
  // Read counter when system idles
  uint8_t idleReadIndex = 0;

  //
  // Average from sensors (well UART + Slave RX)
  sensorProto::LevelAverage sensorWell, sensorMain;

  bool isWorkRead = false;
  bool isWellReadSent = false;
  bool wellWareSeen = false;
  uint8_t wellWareMask = 0;
  bool wellWareEverOk = false;
  unsigned long wellWareListenUntil = 0;
  bool wellWareHaveTemps = false;
  // Bits 0..2: channels that finished the 120 s settle. The screen uses
  // wellWareT before those bits are set. Defrost waits for them.
  uint8_t wellWareSettled = 0;
  bool wellWareForceAsk = false;
  bool wellWareReportAsk = false;
  // When 0x01 went out. 0 means no distance command is waiting.
  unsigned long wellSentMs = 0;

  // Idle: nothing on the wire. Sent: 0x01 just written. Done: a distance
  // frame was taken (distance may be 0). Miss / Stored are set by readWell.
  enum class WellPass : uint8_t { Idle, Sent, Done, Miss, Stored };
  int16_t wellWareT[wellware::TEMP_SLOTS] = {
      wellware::TEMP_MISSING, wellware::TEMP_MISSING, wellware::TEMP_MISSING};
  unsigned long wellWarePollMs = 0;
  uint8_t helloBuf[8] = {};
  uint8_t helloN = 0;
  bool coolHave = false;
  float coolRate = 0;
  float coolLastC = 0;
  unsigned long coolLastMs = 0;

  //
  // Final average valuse from sensors
  uint8_t well;
  uint8_t main;

  // Session only. Set from the time screen when the well sensor is dead.
  bool wellRunWithoutLevel = false;

  //
  // Well water temperature
  float wellWaterTemp = 0;

public:
  Read() : com(pinMainRx, -1) {}

  void begin() {
    //
    // UAR begins
    com.begin(BaudSlaveRx);
    //
    //
    timerIdle.start(LevelRefreshTimeIdle, AsyncDelay::MILLIS);

#ifdef WELL_MEASURE_DEFAULT
    //
    // Well tank sensor default mode
    pinMode(pinWellEcho, INPUT);
    pinMode(pinWellSend, OUTPUT);
#endif

#ifdef WELL_MEASURE_UART_47K
    Serial3.begin(9600);
    pinMode(14, OUTPUT);
    pinMode(15, INPUT);
    // menu.begin waits 2 s after this, then heat and the display wait too.
    // Keep the listen window open into the first loops so the boot hellos
    // sitting in the UART buffer are still taken. WellWare.md.
    this->wellWareListenUntil = millis() + 6000;
#endif

    //
    // Main tank Slave pins
    pinMode(pinMainPower, OUTPUT);
    digitalWrite(pinMainPower, LOW);

    //  attachInterrupt(digitalPinToInterrupt(pinWellEcho), echoInterrupt,
    //  CHANGE);
  }

  void loop() {
    if (millis() < 200)
      return;

    this->debug();

    if (spanMx.active()) {
      sensorWell.error = 0;
      sensorMain.error = 0;
    }

    // The well distance read uses Serial3 first. WellWare asks only after
    // that reply is in (or the sensor stays silent). See WellWare.md.
#ifdef WELL_MEASURE_UART_47K
    if (this->listeningForHello()) {
      this->serviceWellWare(WellPass::Idle);
    } else {
      WellPass pass = WellPass::Idle;
      if (!sensorWell.done /*&& sensorWell.error < DisableSensorError*/)
        pass = this->readWell();
      this->serviceWellWare(pass);
    }
#else
    if (!sensorWell.done /*&& sensorWell.error < DisableSensorError*/)
      this->readWell();
#endif

    if (!sensorMain.done /*&& sensorMain.error < DisableSensorError*/) {
      powerMain.start(TimeoutPowerSlave,
                      AsyncDelay::MILLIS); // Set power downtime for main sensor
      this->readMain();
    }

    this->readAtIdle(); // Monitoring
    this->readAtWork(); // Pumping

    if (powerMain.isExpired() && spanMd.active()) {
      if (digitalRead(pinMainPower)) {
        dbgLn("MAIN /Powerdown/ sensor");
        digitalWrite(pinMainPower, LOW);
      }
    }

    if (spanLg.active() && sensorMain.done)
      mainTank::observeMainSample(this->main);
    /*
            if (spanLg.active()) {
                if (sensorWell.error >= DisableSensorError)
                    Serial.println(F("Warning: Unable to read well sensor!"));
                if (sensorMain.error >= DisableSensorError)
                    Serial.println(F("Warning: Unable to read main sensor!"));
            }
            */
  }

  void test() {
    digitalWrite(pinLed, HIGH);
    digitalWrite(pinMainPower, HIGH);

    uint8_t val = 0;
    while (com.available() > 0)
      val = com.read();

    if (val > 0) {

      Serial.println(val);
    }
  }

  //
  // Output to pass  information from this methods
  //
  uint8_t getWellLevel() { return this->well; }

  bool isWellReady() { return sensorWell.done; }

  // Same missing case as the home screen [-?-]: no finished sample, and the
  // stored distance is 0 or past the empty mark.
  bool wellLevelMissing() {
    if (sensorWell.done)
      return false;
    return this->well == 0 || this->well > LevelSensorWellMin;
  }

  bool ignoreWellLevel() { return this->wellRunWithoutLevel; }

  // Outside air under 4 °C. A missing reading is not treated as cold.
  bool outsideBelowGap() const {
    const int16_t outside = this->wellWareT[wellware::Outside];
    return wellware::tempOk(outside) && wellware::tempC(outside) < 4.0f;
  }

  // Surface water already in the freeze cycle (DefrostSched.h FREEZE_C).
  bool wellWaterFreezing() const {
    const int16_t water = this->wellWareT[wellware::Water];
    return wellware::tempOk(water) && wellware::tempC(water) < defrost::FREEZE_C;
  }

  void toggleWellBypass() {
    this->wellRunWithoutLevel = !this->wellRunWithoutLevel;
  }

  uint8_t getMainLevel() { return this->main; }

  //
  // Verifies both tanks levels
  bool atNorm() {
    if (this->well < 19 || this->main < 19)
      return false;
    if (this->main > LevelSensorMainMin)
      return false;
    if (this->well > LevelSensorWellMin)
      return false;

    return true;
  }

  //
  // Temperature inside the mode tank used for winter anti-freeze mode
  float getWellWaterTemp() { return this->wellWaterTemp; }

  bool wellWarePresent() const { return this->wellWareSeen; }

  // Temperatures from the probe. Month is filled by the caller. WellWare.md.
  defrost::Snap wellWareSnap() const {
    defrost::Snap snap;
    // A probe that has not finished its 120 s settle must not look like a
    // failed probe, or winter would start the fixed cycle. A hello or a
    // temperature frame of missing values both count as still settling.
    const bool settling =
        !this->wellWareEverOk &&
        (this->wellWareMask != 0 || this->wellWareHaveTemps);
    snap.present = this->wellWareSeen && !settling;
    // An early reading is on the screen already. Freeze control waits
    // until that channel has held still. WellWare.md.
    snap.waterOk = (this->wellWareSettled & (1u << wellware::Water)) != 0 &&
                   wellware::tempOk(this->wellWareT[wellware::Water]);
    snap.outsideOk =
        (this->wellWareSettled & (1u << wellware::Outside)) != 0 &&
        wellware::tempOk(this->wellWareT[wellware::Outside]);
    snap.mainPumpOk =
        (this->wellWareSettled & (1u << wellware::MainPump)) != 0 &&
        wellware::tempOk(this->wellWareT[wellware::MainPump]);
    snap.water = wellware::tempC(this->wellWareT[wellware::Water]);
    snap.outside = wellware::tempC(this->wellWareT[wellware::Outside]);
    snap.mainPump = wellware::tempC(this->wellWareT[wellware::MainPump]);
    snap.haveRate = this->coolHave;
    snap.coolCPerHour = this->coolRate;
    return snap;
  }

  int16_t wellWareDeci(uint8_t slot) const {
    if (slot >= wellware::TEMP_SLOTS)
      return wellware::TEMP_MISSING;
    return this->wellWareT[slot];
  }

  //
  // Sorter period for sensors
  void startWorkRead() {

    if (!this->isWorkRead) {
      this->resetLevels();
      this->startShortReadTimer();
      this->isWorkRead = true;
      dbgLn(F("Work read /Start/"));
    }
  }

  void stopWorkRead() {
    if (ctrlWell.isOn() || ctrlMain.isOn())
      return; // do not interrupt when working ...
    // dbgLn(F("Work read /Stop/"));
    this->isWorkRead = false;
  }

  bool isWork() { return this->isWorkRead; }

  void resetLevels() {
    sensorWell.done = false;
    if (!isWorkRead)
      sensorWell.error = 0;
    sensorMain.done = false;
    if (!isWorkRead)
      sensorMain.error = 0;
  }

  //
  // Overwrites value
  void setWell(uint8_t value) { this->well = value; }

  //
  // Overwrites value
  void setMain(uint8_t value) { this->main = value; }

  void expireWorkTimer() { timerWork.expire(); }

  // Home OK: measure both tanks again, then ask WellWare once the well
  // reply has been taken. WellWare.md.
  void refreshReadings() {
    this->wellWareForceAsk = true;
    this->wellSentMs = 0;
    this->resetLevels();
    this->startShortReadTimer();
    this->isWorkRead = true;
  }

private:
  //
  // When pumps are on or displays tank levels, this timer will be executed.
  void startShortReadTimer() {
    if (this->main < 22)
      // When main tanks is reaching almost full is good to switch to faster
      // read,
      //  since the pumping is faster than well.
      timerWork.start(LevelRefreshTimeWork / 2, AsyncDelay::MILLIS);
    else
      // A common time to read tank levels faster.
      timerWork.start(LevelRefreshTimeWork, AsyncDelay::MILLIS);
  }

  bool listeningForHello() const {
    return !this->wellWareSeen && millis() < this->wellWareListenUntil;
  }

  void noteWellWareByte(uint8_t byte) {
    if (this->helloN < sizeof(this->helloBuf))
      this->helloBuf[this->helloN++] = byte;
    else {
      for (uint8_t i = 1; i < sizeof(this->helloBuf); ++i)
        this->helloBuf[i - 1] = this->helloBuf[i];
      this->helloBuf[sizeof(this->helloBuf) - 1] = byte;
    }
    uint8_t mask = 0;
    if (wellware::parseHello(this->helloBuf, this->helloN, mask)) {
      this->wellWareSeen = true;
      this->wellWareMask = mask;
    }
  }

  void noteCooling() {
    if (!wellware::tempOk(this->wellWareT[wellware::Water]))
      return;
    const float water = wellware::tempC(this->wellWareT[wellware::Water]);
    if (ctrlWell.isOn()) {
      this->coolHave = false;
      this->coolLastC = water;
      this->coolLastMs = millis();
      return;
    }
    if (this->coolLastMs == 0) {
      this->coolLastC = water;
      this->coolLastMs = millis();
      return;
    }
    const unsigned long elapsed = millis() - this->coolLastMs;
    if (elapsed < 60000UL)
      return;
    const float hours = static_cast<float>(elapsed) / 3600000.0f;
    float sample = (this->coolLastC - water) / hours;
    if (sample < 0.0f)
      sample = 0.0f;
    this->coolRate = this->coolHave ? (this->coolRate * 0.7f + sample * 0.3f)
                                    : sample;
    this->coolHave = true;
    this->coolLastC = water;
    this->coolLastMs = millis();
  }

  void printWellWareSlot(const __FlashStringHelper *name, uint8_t slot) {
    if (!wellware::tempOk(this->wellWareT[slot]))
      cmd.print(name, F("--"));
    else
      cmd.print(name, wellware::tempC(this->wellWareT[slot]));
  }

  void printWellWare() {
    cmd.print(F("Present:"), this->wellWareSeen ? F("yes") : F("no"));
    cmd.print(F("Answered:"), this->wellWareHaveTemps ? F("yes") : F("no"));
    this->printWellWareSlot(F("Water:"), wellware::Water);
    this->printWellWareSlot(F("Outside:"), wellware::Outside);
    this->printWellWareSlot(F("Pump:"), wellware::MainPump);
  }

  // Send 0x02 and keep the reply. A parsed frame means the probe is there.
  bool askWellWare() {
    while (Serial3.available())
      Serial3.read();
    Serial3.write(wellware::ASK);
    Serial3.flush();

    uint8_t buf[wellware::TEMP_LEN + 4];
    uint8_t count = 0;
    const unsigned long until = millis() + 120;
    while (millis() < until && count < sizeof(buf)) {
      if (Serial3.available())
        buf[count++] = static_cast<uint8_t>(Serial3.read());
    }
    int16_t temps[wellware::TEMP_SLOTS];
    uint8_t settled = 0;
    const bool answered = wellware::parseTemps(buf, count, temps, &settled);
    if (answered) {
      this->wellWareSettled = settled;
      for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot) {
        this->wellWareT[slot] = temps[slot];
        if ((settled & (1u << slot)) != 0 && wellware::tempOk(temps[slot]))
          this->wellWareEverOk = true;
      }
      this->wellWareSeen = true;
      this->wellWareHaveTemps = true;
      this->wellWarePollMs = millis();
      if ((settled & (1u << wellware::Water)) != 0)
        this->noteCooling();
    }
    while (Serial3.available())
      Serial3.read();
    // A miss counts too, so the next ask waits out its interval.
    this->wellWarePollMs = millis();
    return answered;
  }

  // True when Serial3 is not holding a distance command or its reply.
  bool wellLineSettled(WellPass pass) {
    if (pass == WellPass::Sent)
      return false;
    if (pass == WellPass::Stored || pass == WellPass::Miss)
      return true;
    if (Serial3.available())
      return false;
    if (this->wellSentMs == 0)
      return sensorWell.done;
    return millis() - this->wellSentMs >= 400;
  }

  unsigned long workReadInterval() const {
    // Same split as startShortReadTimer: a nearly full main tank is faster.
    if (this->main < 22)
      return LevelRefreshTimeWork / 2;
    return LevelRefreshTimeWork;
  }

  void reportWellWareAsk(bool answered) {
    if (!this->wellWareReportAsk)
      return;
    this->wellWareReportAsk = false;
    cmd.print(F("Request:"), answered ? F("answered") : F("no answer"));
    this->printWellWare();
  }

  // Idle burst is about to take this span for a well sample.
  bool wellReadDue() {
    if (!sensorWell.done)
      return true;
    return timerIdle.isExpired() && spanLg.active();
  }

  // Screen off, no work reads. Below 4 °C (or no outside sample yet) is
  // hourly. At 4 °C and warmer the air is out of that danger, so the ask
  // waits six hours. WellWare.md.
  unsigned long idleWellWareMs() const {
    const int16_t outside = this->wellWareT[wellware::Outside];
    if (wellware::tempOk(outside) && !this->outsideBelowGap())
      return 6UL * 60UL * 60UL * 1000UL;
    return 60UL * 60UL * 1000UL;
  }

  // Ask the probe after the well tank, never on the same pass as 0x01.
  // Home screen / pumps follow each level sample.
  // ware.ok 1 and the home OK button set wellWareForceAsk. WellWare.md.
  void serviceWellWare(WellPass pass) {
#ifdef WELL_MEASURE_UART_47K
    if (pass == WellPass::Sent)
      this->wellSentMs = millis();

    if (this->listeningForHello()) {
      if (!this->wellWareForceAsk) {
        while (Serial3.available())
          this->noteWellWareByte(static_cast<uint8_t>(Serial3.read()));
        return;
      }
      this->wellWareForceAsk = false;
      this->reportWellWareAsk(this->askWellWare());
      return;
    }

    if (this->wellWareForceAsk) {
      if (!this->wellLineSettled(pass))
        return;
      this->wellWareForceAsk = false;
      this->wellSentMs = 0;
      this->reportWellWareAsk(this->askWellWare());
      return;
    }

    if (!this->wellLineSettled(pass))
      return;

    // Screen on, or a pump running: the well is read on the work interval.
    // Take temperatures once that sample is in. A silent sensor still gets
    // one ask per work interval, after the wait for its frame.
    if (this->isWorkRead) {
      if (pass == WellPass::Stored) {
        this->wellSentMs = 0;
        this->askWellWare();
        return;
      }
      // A bad frame is not a level. Don't follow every one of those.
      if (pass == WellPass::Miss) {
        this->wellSentMs = 0;
        if (this->wellWarePollMs == 0 ||
            millis() - this->wellWarePollMs >= this->workReadInterval())
          this->askWellWare();
        return;
      }
      if (pass == WellPass::Idle && this->wellSentMs != 0 &&
          millis() - this->wellSentMs >= 400 && !Serial3.available() &&
          (this->wellWarePollMs == 0 ||
           millis() - this->wellWarePollMs >= this->workReadInterval())) {
        this->wellSentMs = 0;
        this->askWellWare();
      }
      return;
    }

    this->wellSentMs = 0;
    // Leave the span for the well when a level sample is due.
    if (this->wellReadDue() || !spanLg.active())
      return;
    if (this->wellWarePollMs != 0 &&
        millis() - this->wellWarePollMs < this->idleWellWareMs())
      return;
    this->askWellWare();
#else
    (void)pass;
#endif
  }

  //
  // Read a well tank. Stored is a new level, Miss is a finished but empty
  // frame, Sent is 0x01 just written.
  WellPass readWell() {
    if (sensorWell.done)
      return WellPass::Idle;

    uint16_t distance = 0;
    //
    // About onReadWellSensorDistance:
    //  Read well sensor has two variants of reading distance.
    //  The default type for the module is not recommended since disturbs main
    //  loop. Soldering 47k Ohm resistor for R19 on the module is HIGHLY
    //  recommended, this will enable UART of the module.
    const WellPass pass = onReadWellSensorDistance(distance);
    if (pass != WellPass::Done)
      return pass;
    if (distance == 0) {
      sensorWell.error++;
      return WellPass::Miss;
    }
    dbg(distance);
    pushAverage(sensorWell, distance);
    this->well = sensorWell.average;
    dbg(F(" AVR "));
    dbgLn(this->well);
    return WellPass::Stored;
  }

  //
  // Read Main tank using Slave MCU
  //
  // OneWire setup (Power/Serial)
  // The OneWire Serial is desined to provide a power and
  //  communication from the serial Slave sensor.
  // Https://forum.arduino.cc/t/jsn-sr04t-2-0/456255/10
  void readMain() {
    if (sensorMain.done)
      return;
    if (digitalRead(pinMainPower) && com.isListening()) {
      if (com.available() > 0) {
        uint8_t distance = 0;
        digitalWrite(pinLed, HIGH);
        distance = com.read();
        com.stopListening();
        //
        // Check for available data and read value
        if (distance > 0) {
          pushAverage(sensorMain, distance);
          this->main = sensorMain.average;
          dbg(F("MAIN /UART/ Receiving "));
          dbg(distance);
          dbg(F(" AVR "));
          dbgLn(this->main);
        } else {
          sensorMain.error++;
        }
        digitalWrite(pinLed, LOW);
      }
    } else {
      if (!com.isListening())
        com.listen();
      digitalWrite(pinMainPower, HIGH);
    }
  }

  //
  // Monitors tank levels
  void readAtIdle() {
    //
    // When we idle pumps just will check levels
    if (timerIdle.isExpired()) {
      // this->resetLevels();// old version

      //
      // New iteration
      if (this->idleReadIndex > LevelSensorReads) {
        this->expireWorkTimer();
        this->idleReadIndex = 0;
        timerIdle.repeat();
      }

      if (spanLg.active()) {
        this->resetLevels();
        this->startWorkRead();
        this->idleReadIndex++;
      }
    }
  }

  //
  // When pumps are running we will read in short periods
  void readAtWork() {
    //
    // In case something is run manually
    if ((ctrlMain.isOn() || ctrlWell.isOn()) && !this->isWorkRead) {
      this->isWorkRead = true;
      this->startShortReadTimer();
    }

    if (this->isWorkRead && timerWork.isExpired()) {
      this->resetLevels();
      timerWork.repeat();
    }
  }

  /**
   * Sets average for a sensor.
   * @param sensor
   * @param newValue
   */
  void pushAverage(sensorProto::LevelAverage &sensor, int newValue) {
    sensor.push(newValue);
  }

  //
  // Using UART Serial, resistor 47K soldiered on the module
#ifdef WELL_MEASURE_UART_47K

  /**
   * Parse distance from the sensor /RECOMMENDED/
   * @param distance
   * @return
   */
  WellPass onReadWellSensorDistance(uint16_t &distance) {
    distance = 0;
    if (this->isWellReadSent && Serial3.available()) {
      digitalWrite(pinLed, HIGH);
      byte startByte, dataTop, dataLow, dataSum = 0;
      startByte = Serial3.read();
      // A probe frame must not become a tank level. WellWare.md.
      if (startByte == wellware::MARK) {
        while (Serial3.available())
          Serial3.read();
        return WellPass::Idle;
      }
      if (startByte != 255)
        return WellPass::Done;

      dbg(F("WELL /UART/ Receiving "));

      byte readFrames[3];
      Serial3.readBytes(readFrames, 3);
      digitalWrite(pinLed, LOW);

      dataTop = readFrames[0];
      dataLow = readFrames[1];
      dataSum = readFrames[2];

      uint16_t parsed = 0;
      sensorProto::parseWellUartFrame(startByte, dataTop, dataLow, dataSum,
                                      parsed, verifyCorrection);
      distance = parsed;

      digitalWrite(pinLed, LOW);
      return WellPass::Done; // finish the reading
    } else if (spanLg.active()) {
      Serial3.setTimeout(50);
      Serial3.write(startUartCommand);
      this->isWellReadSent = true;
      return WellPass::Sent;
    }
    return WellPass::Idle;
  }

#endif
  //
  // Using pulseIn method, but not recommended since using delay
#ifdef WELL_MEASURE_DEFAULT
  /**
   * Parse distance from the sensor /BACKUP/
   * @param distance
   * @return
   */
  WellPass onReadWellSensorDistance(uint16_t &distance) {
    digitalWrite(pinWellSend, LOW);
    delayMicroseconds(2);
    digitalWrite(pinWellSend, HIGH);
    delayMicroseconds(10);
    digitalWrite(pinWellSend, LOW);
    //
    // read pulse with timeout for 7700~130cm / 7000 ~120cm
    unsigned long duration = pulseIn(pinWellEcho, HIGH, 7100);

    // Check for timeout accure
    if (duration == 0)
      distance = 0;
    else
      distance = (duration * .0343) / 2;
    return WellPass::Done;
  }

#endif

  /**
   * Handles debug
   */
  void debug() {
    cmd.set(F("well"), this->well, F("Overwrite well tank level."));
    cmd.set(F("main"), this->main, F("Overwrite main tank level."));

    if (cmd.show(F("well"), F("Show well tank level.")))
      cmd.print(F("Well level is:"), this->well);

    if (cmd.show(F("main"), F("Show main tank level.")))
      cmd.print(F("Main level is:"), this->well);

    if (cmd.show(F("mpwr"), F("Shows state of Main power")))
      cmd.print(F("Main pwr state:"), digitalRead(pinMainPower));

    uint8_t pwr = 0;
    if (cmd.set(F("mpwr"), pwr, F("Overwrite main power state."))) {
      digitalWrite(pinMainPower, pwr);
      cmd.print(F("Main pwr state:"), digitalRead(pinMainPower));
    }

    float tmp = 0;
    if (cmd.set(F("well:tmp"), tmp, F("Overwrite well water temperature."))) {
      this->wellWaterTemp = tmp;
      cmd.print(F("Changed water temp:"), this->wellWaterTemp);
    }

    if (cmd.show(F("ware.ok"), F("Is WellWare there, and did it answer.")))
      this->printWellWare();

    uint8_t ask = 0;
    if (cmd.set(F("ware.ok"), ask, F("1 asks WellWare for temperatures."))) {
      if (ask != 0) {
        this->wellWareForceAsk = true;
        this->wellWareReportAsk = true;
      }
    }
  }
};

#endif
