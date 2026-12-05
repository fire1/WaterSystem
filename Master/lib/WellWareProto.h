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
constexpr uint8_t TEMP_SLOTS = 4;
constexpr uint8_t HELLO_LEN = 5;
constexpr uint8_t TEMP_LEN = 12; // mark, ask, count, 4 x int16, checksum

enum Slot : uint8_t { Hood = 0, Bottom = 1, Pump = 2, Outside = 3 };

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

inline void writeTemps(const int16_t temps[TEMP_SLOTS], uint8_t out[TEMP_LEN]) {
  out[0] = MARK;
  out[1] = ASK;
  out[2] = TEMP_SLOTS;
  for (uint8_t i = 0; i < TEMP_SLOTS; ++i) {
    const uint16_t word = static_cast<uint16_t>(temps[i]);
    out[3 + i * 2] = static_cast<uint8_t>(word >> 8);
    out[4 + i * 2] = static_cast<uint8_t>(word);
  }
  out[TEMP_LEN - 1] = checksum(out, TEMP_LEN - 1);
}

inline bool parseTemps(const uint8_t *bytes, uint8_t count, int16_t temps[TEMP_SLOTS]) {
  if (bytes == nullptr || count < TEMP_LEN)
    return false;
  for (uint8_t i = 0; i + TEMP_LEN <= count; ++i) {
    if (bytes[i] != MARK || bytes[i + 1] != ASK || bytes[i + 2] != TEMP_SLOTS)
      continue;
    if (checksum(bytes + i, TEMP_LEN - 1) != bytes[i + TEMP_LEN - 1])
      continue;
    for (uint8_t slot = 0; slot < TEMP_SLOTS; ++slot) {
      temps[slot] = static_cast<int16_t>(
          (static_cast<uint16_t>(bytes[i + 3 + slot * 2]) << 8) |
          bytes[i + 4 + slot * 2]);
    }
    return true;
  }
  return false;
}

inline bool tempOk(int16_t deciC) { return deciC != TEMP_MISSING; }

inline float tempC(int16_t deciC) { return static_cast<float>(deciC) / 10.0f; }

} // namespace wellware

#endif
