#ifndef WellWare_Proto_h
#define WellWare_Proto_h

#include <stdint.h>

// Wire format for the well-tank probe. Behavior: WellWare/WellWare.md
// Master uses the same header as Master/lib/WellWareProto.h. Keep the two copies identical.

namespace wellware {

constexpr uint8_t MARK = 0xA5; // not 0xFF, so it is not a distance frame
constexpr uint8_t ASK = 0x02;  // Mega -> probe. Sensor commands 0x01/0x00/0x55 are not used.
constexpr uint8_t HELLO_H = 'H';
constexpr uint8_t HELLO_I = 'I';
constexpr int16_t TEMP_MISSING = 32767;
constexpr uint8_t TEMP_SLOTS = 3;
constexpr uint8_t HELLO_LEN = 5;
// mark, ask, count, then one record per slot, then checksum.
// A record is the binary address (0, 1, 2) and a big-endian int16. No text.
constexpr uint8_t TEMP_RECORD = 3;
constexpr uint8_t TEMP_LEN = 3 + TEMP_SLOTS * TEMP_RECORD + 1;

// Address 0 is A0 well water, on a buoy at the surface.
// Address 1 is A1 outside air. Address 2 is A2 main pump.
enum Slot : uint8_t { Water = 0, Outside = 1, MainPump = 2 };

inline uint8_t checksum(const uint8_t *bytes, uint8_t count) {
  uint16_t sum = 0;
  for (uint8_t i = 0; i < count; ++i)
    sum = static_cast<uint16_t>(sum + bytes[i]);
  return static_cast<uint8_t>(sum);
}

inline void writeHello(uint8_t mask, uint8_t out[HELLO_LEN]) {
  out[0] = MARK;
  out[1] = HELLO_H;
  out[2] = HELLO_I;
  out[3] = mask;
  out[4] = checksum(out, 4);
}

inline bool parseHello(const uint8_t *bytes, uint8_t count, uint8_t &mask) {
  if (bytes == nullptr || count < HELLO_LEN)
    return false;
  for (uint8_t i = 0; i + HELLO_LEN <= count; ++i) {
    if (bytes[i] != MARK || bytes[i + 1] != HELLO_H || bytes[i + 2] != HELLO_I)
      continue;
    if (checksum(bytes + i, 4) != bytes[i + 4])
      continue;
    mask = bytes[i + 3];
    return true;
  }
  return false;
}

// Low nibble of byte 2 is the slot count. Bits 4..6 are the settle mask:
// bit 4 water, bit 5 outside, bit 6 main pump. A mask of 0 is the early
// reading, sent so the screen can show the sensor before it has settled.
inline void writeTemps(const int16_t temps[TEMP_SLOTS], uint8_t out[TEMP_LEN],
                       uint8_t settledMask = 0) {
  out[0] = MARK;
  out[1] = ASK;
  out[2] = static_cast<uint8_t>(TEMP_SLOTS | ((settledMask & 0x07) << 4));
  for (uint8_t slot = 0; slot < TEMP_SLOTS; ++slot) {
    const uint8_t at = static_cast<uint8_t>(3 + slot * TEMP_RECORD);
    const uint16_t word = static_cast<uint16_t>(temps[slot]);
    out[at] = slot;
    out[at + 1] = static_cast<uint8_t>(word >> 8);
    out[at + 2] = static_cast<uint8_t>(word);
  }
  out[TEMP_LEN - 1] = checksum(out, TEMP_LEN - 1);
}

inline bool parseTemps(const uint8_t *bytes, uint8_t count,
                       int16_t temps[TEMP_SLOTS], uint8_t *settledMask = nullptr) {
  if (bytes == nullptr || count < TEMP_LEN)
    return false;
  for (uint8_t i = 0; i + TEMP_LEN <= count; ++i) {
    if (bytes[i] != MARK || bytes[i + 1] != ASK ||
        (bytes[i + 2] & 0x0F) != TEMP_SLOTS)
      continue;
    if (checksum(bytes + i, TEMP_LEN - 1) != bytes[i + TEMP_LEN - 1])
      continue;
    bool addressesOk = true;
    for (uint8_t slot = 0; slot < TEMP_SLOTS; ++slot) {
      const uint8_t at = static_cast<uint8_t>(i + 3 + slot * TEMP_RECORD);
      if (bytes[at] != slot) {
        addressesOk = false;
        break;
      }
      temps[slot] = static_cast<int16_t>(
          (static_cast<uint16_t>(bytes[at + 1]) << 8) | bytes[at + 2]);
    }
    if (!addressesOk)
      continue;
    if (settledMask != nullptr)
      *settledMask = static_cast<uint8_t>((bytes[i + 2] >> 4) & 0x07);
    return true;
  }
  return false;
}

inline bool tempOk(int16_t deciC) { return deciC != TEMP_MISSING; }

inline float tempC(int16_t deciC) { return static_cast<float>(deciC) / 10.0f; }

} // namespace wellware

#endif
