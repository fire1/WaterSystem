#ifndef DefrostMode_h
#define DefrostMode_h

#include "../DefrostSched.h"
#include "../Mode.h"
#include "../Pump.h"
#include "../Read.h"

// Fixed cycle used only when the well probe is absent.
// With WellWare present, the break comes from the tank. See WellWare/WellWare.md.
#define DEFROST_RUNTIME 12
#define DEFROST_BREAK 50

class DefrostMode : public Mode {
public:
  DefrostMode() {}

  const __FlashStringHelper *title() override { return F("Defrost"); }

  RunWell well(Read *read) override {
    defrost::Snap snap = read->wellWareSnap();
    if (this->getTime() != nullptr && this->getTime()->isConn()) {
      snap.month = static_cast<uint8_t>(this->getTime()->now().month());
      snap.seasonKnown = true;
    }

    if (snap.present) {
      const defrost::Plan plan = defrost::schedule(snap, read->getWellLevel());
      if (plan.hold || plan.runtimeMin == 0) {
        if (spanLg.active())
          dbgLn(F("[DEFROST] hold, tank is warm"));
        return RunWell{0, 0};
      }
      if (spanLg.active())
        dbgLn(F("[DEFROST] scheduled from tank temperatures"));
      return RunWell{plan.runtimeMin, plan.breakMin};
    }

    if (!this->startAllowed()) {
      if (spanLg.active())
        dbgLn(F("[DEFROST] hold, air above cold+3"));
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
