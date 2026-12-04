// Data.h
#ifndef Data_H
#define Data_H

#include <Arduino.h>
#include <EEPROM.h>
#include <avr/pgmspace.h>

// Helper to get mode title without needing ModeInterface here
extern const __FlashStringHelper* getModeTitle(uint8_t idx);

class Data {
public:
    Data(uint8_t numOptions, const char *const *PROGMEM names, uint8_t eepromAddress)
            : numOptions(numOptions), eepromAddress(eepromAddress) {
        dataNames = names;
        readEepRom();
    }

    void next() {
        index = (index + 1) % numOptions;
        /*
        dbg(F("Index "));
        dbg(numOptions);
        dbg(' ');
        dbgLn(this->index);
        */
    }

    void back() {
        index = (index - 1 + numOptions) % numOptions;
        //dbgLn(this->index);
    }

    // Returns a RAM pointer to a space-padded name with given width
    const char* getName(uint8_t width) {
        static char buffer[17]; // LCD lines are 16 chars max
        if (width > 16) width = 16;

        // Prefill with spaces
        memset(buffer, ' ', width);
        buffer[width] = '\0';

        PGM_P src = NULL;
        if (dataNames) {
            // Read pointer to PROGMEM string
            return pgm_read_word(&(dataNames[index]));
        } else {
            const __FlashStringHelper* t = getModeTitle(index);
            if (t) {
                src = (PGM_P)t;
            } else if (index + 1 == numOptions) {
                // Last slot is off (nullptr in modes[])
                src = PSTR("Idle / 3d");
            }
        }

        // Copy up to width bytes from PROGMEM, stop on NUL, preserve trailing spaces
        if (src) {
            for (uint8_t i = 0; i < width; ++i) {
                uint8_t c = pgm_read_byte(src + i);
                if (!c) break;
                buffer[i] = (char)c;
            }
        }

        buffer[width] = '\0';
        return buffer;
    }

    uint8_t value() {
        return this->index;
    }

    void save() {
        //
        // Check for changes
        uint8_t value = static_cast<uint8_t>(index);
        if (stored != value)
            EEPROM.write(eepromAddress, value);
    }

    void setIndex(uint8_t index) {
        this->index = index;
        //  dbgLn(this->index);
    }

    //
    // Returns length all available options
    uint8_t length() {
        return this->numOptions;
    }

private:
    /** 6-mode table: Moon Tides, 3h + Moon, 1-Hour, 3-Hour, Defrost, Idle. */
    static constexpr uint8_t MODE_LAYOUT_MARKER = 0xA8;
    /** Previous 7-mode table (Winter still selectable). */
    static constexpr uint8_t MODE_LAYOUT_MARKER_V6 = 0xA7;
    /** Previous 5-mode table (no 1-Hour, no Defrost). */
    static constexpr uint8_t MODE_LAYOUT_MARKER_V5 = 0xA6;
    /** Previous 4-mode table (no fixed 3-Hour). */
    static constexpr uint8_t MODE_LAYOUT_MARKER_V4 = 0xA5;
    static constexpr uint8_t MODE_LAYOUT_MARKER_ADDR = 3;

    uint8_t stored;
    uint8_t numOptions;
    uint8_t eepromAddress;
    const char *const *PROGMEM dataNames;

    uint8_t index = 0;

    void readEepRom() {
        uint8_t storedValue = EEPROM.read(eepromAddress);

        // Well-mode EEPROM layout migrations (address 2).
        // Slots: 0 Moon Tides, 1 3h + Moon, 2 1-Hour, 3 3-Hour,
        //        4 Defrost, 5 Idle. Winter is no longer selectable.
        if (eepromAddress == 2 &&
            EEPROM.read(MODE_LAYOUT_MARKER_ADDR) != MODE_LAYOUT_MARKER) {
            const uint8_t prev = EEPROM.read(MODE_LAYOUT_MARKER_ADDR);
            if (prev == MODE_LAYOUT_MARKER_V6) {
                switch (storedValue) {
                    case 0: break;                 // Moon Tides
                    case 1: break;                 // 3h + Moon
                    case 2: break;                 // 1-Hour
                    case 3: break;                 // 3-Hour
                    case 4: break;                 // Defrost
                    case 5: storedValue = 5; break; // Winter → Idle
                    case 6: storedValue = 5; break; // Idle
                    default: storedValue = 5; break;
                }
            } else if (prev == MODE_LAYOUT_MARKER_V5) {
                switch (storedValue) {
                    case 0: break;                 // Moon Tides
                    case 1: break;                 // 3h + Moon
                    case 2: storedValue = 3; break; // 3-Hour
                    case 3: storedValue = 5; break; // Winter → Idle
                    case 4: storedValue = 5; break; // Idle
                    default: storedValue = 5; break;
                }
            } else if (prev == MODE_LAYOUT_MARKER_V4) {
                switch (storedValue) {
                    case 0: break;                 // Moon Tides
                    case 1: break;                 // 3h + Moon
                    case 2: storedValue = 5; break; // Winter → Idle
                    case 3: storedValue = 5; break; // Idle
                    default: storedValue = 5; break;
                }
            } else {
                // Former 12-entry table → current slots.
                switch (storedValue) {
                    case 2:  storedValue = 2; break; // 1-Hour
                    case 3:  storedValue = 3; break; // 3-Hour
                    case 9:  storedValue = 5; break; // Winter → Idle
                    case 10: storedValue = 1; break; // 3h + Moon
                    case 11: storedValue = 0; break; // Moon Tides
                    default: storedValue = 5; break; // unsupported → Idle
                }
            }
            EEPROM.update(eepromAddress, storedValue);
            EEPROM.update(MODE_LAYOUT_MARKER_ADDR, MODE_LAYOUT_MARKER);
        }

        stored = index = (storedValue < numOptions) ? storedValue : 0;
    }
};

#endif
