#ifndef WellWareStore_h
#define WellWareStore_h

// Auto-defrost toggle. See WellWare/WellWare.md
// EEPROM: 4 and 5 are the clock (Time.h). This byte is 6.

#include <EEPROM.h>
#include <stdint.h>

namespace wellStore {

constexpr uint8_t ADDR_AUTO = 6;

inline bool autoOn() { return EEPROM.read(ADDR_AUTO) != 0; }

inline void setAuto(bool on) { EEPROM.update(ADDR_AUTO, on ? 1 : 0); }

} // namespace wellStore

#endif
