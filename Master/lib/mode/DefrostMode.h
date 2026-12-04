#ifndef DefrostMode_h
#define DefrostMode_h

#include "../Mode.h"
#include "../Pump.h"
#include "../Read.h"

// Same cycle as 1-Hour: 12 min run, 50 min rest.
#define DEFROST_RUNTIME 12
#define DEFROST_BREAK 50

// Well circulation while the air is near the "too cold to run" limit.
// Starts on the 1-hour cycle at or below OPT_PROTECT_COLD + OPT_DEFROST_ABOVE_C.
class DefrostMode : public Mode {
public:
  DefrostMode() {}

  const __FlashStringHelper *title() override { return F("Defrost"); }

  RunWell well(Read *read) override {
    (void)read;

    if (!this->startAllowed()) {
      if (spanLg.active())
        dbgLn(F("[DEFROST] hold, air above cold+3"));
      // runtime 0 skips pumpWell, so a finished run is not started again.
      return RunWell{0, 0};
    }

    if (spanLg.active())
      dbgLn(F("[DEFROST] hourly well cycle"));

    return RunWell{DEFROST_RUNTIME, DEFROST_BREAK};
  }

private:
  bool startAllowed() {
#ifndef OPT_PROTECT_COLD
    return false;
#else
    if (this->getTime() == nullptr || !this->getTime()->isConn())
      return false;

    const float limit = (float)OPT_PROTECT_COLD + (float)OPT_DEFROST_ABOVE_C;
    return this->getTime()->getTemp() <= limit;
#endif
  }
};

#endif
