//
// Menu
//
#ifndef Draw_h
#define Draw_h

#include <AsyncDelay.h>
#include <LiquidCrystal.h>
#include "Glob.h"

class Draw : public DrawInterface {
private:
    AsyncDelay stopDisplay;
    Buzz *buzz;
    Read *read;

    AsyncDelay sleepLed;
    AsyncDelay warnLock;

    String warnMsg;
    String latchedMsg;
    uint8_t latchedIndex = 0;
    bool warnLatched = false;

    enum HoldState {
        None = 0,
        Tick = 1,
        Hold = 2,
    };

    unsigned long debounceTime = 0;
    uint8_t lastBtnPress = 0;
    uint8_t cursor = 0;
    bool displayOn = true;
    bool isEdit = false;
    bool isHold = false;
    bool isDraw = false;
    bool isWarn = false;

    /**
      * Method to capture button presses
      */
    bool onClick(uint8_t pinBtn) {

        if (!lastBtnPress && !digitalRead(pinBtn) && millis() + debounceTime > BtnDebounceTime) {
            lastBtnPress = pinBtn;
            debounceTime = 0;
            stopDisplay.restart();
            return true;
        }

        if (!digitalRead(pinBtn) && !lastBtnPress) {
            debounceTime = millis();
        }

        if (lastBtnPress == pinBtn && digitalRead(pinBtn))
            lastBtnPress = 0;

        return false;
    }

    /**
      * Method to hold button presses
      */
    HoldState onHold(uint8_t pinBtn) {

        byte state = digitalRead(pinBtn);

        if (state == LOW) {
            debounceTime = millis();
            lastBtnPress = pinBtn;
        }


        if (!lastBtnPress && digitalRead(pinBtn) && millis() + debounceTime > BtnDebounceTime) {
            if (millis() + debounceTime > BtnHoldTime) {
                //
                // Notify the user and mark as hold state
                this->isHold = true;
            }
        } else if (lastBtnPress == pinBtn && !digitalRead(pinBtn)) {

            if (this->isHold) {
                this->isHold = false;
                return Draw::Hold;
            }
            //
            // Return tick instead of hold
            return Draw::Tick;
        }
        return Draw::None;
    }

    /**
      * Handles home special options
      */
    void homeOptions() {
        if (this->cursor == 0 && this->displayOn) {

            if (this->onClick(pinBtnOk)) {
                // Tanks first; WellWare follows once that well reply is in.
                read->refreshReadings();
                buzz->save();
                dbgLn(F("Force read..."));
            }

            if (spanMd.active()) {
                read->startWorkRead();
            }
        }
    }

    /**
     * Warning just woke the screen: swallow buttons so they neither
     * navigate away nor count as activity that resets idle sleep.
     */
    bool warnInputLocked() {
        return this->isWarn && !this->warnLock.isExpired();
    }

    void input() {
        if (this->warnInputLocked())
            return;

        if (!this->displayOn) {
            if (this->onClick(pinBtnOk) || this->onClick(pinBtnBack) || this->onClick(pinBtnNext) ||
                this->onClick(pinBtnWell) || this->onClick(pinBtnMain)) {
                this->weakUpDisplay();
                return;
            }
        }

        if (!this->displayOn || this->isEdit) {
            return;
        }

        //
        // Present enter
        if (this->onClick(pinBtnOk) && !this->isEdit) {
            dbgLn(F("BTN OK pressed"));
            if (this->cursor > 0) {
                buzz->enter();
                this->isEdit = true;
            }
        }


        //
        // Pressed next
        if (this->onClick(pinBtnNext)) {
            dbgLn(F("BTN Next pressed"));
            buzz->click();
            this->cursor++;
        }
        //
        // Pressed back
        if (this->onClick(pinBtnBack)) {
            dbgLn(F("BTN Back pressed"));
            buzz->click();
            this->cursor--;
        }

        if (this->onClick(pinBtnWell)) {
            dbgLn(F("BTN Well pressed"));
            buzz->mode();
            this->cursor = 5;
        }

        if (this->onClick(pinBtnMain)) {
            buzz->mode();
            dbgLn(F("BTN Main pressed"));
            this->cursor = 6;
        }
    }


    //
    // Pump edit
    void edit(Data *data) {
        this->isDraw = true;
        if (!this->isEdit) return;

        //
        // Pressed next
        if (this->onClick(pinBtnNext)) {
            //  dbgLn(F("Data next "));
            buzz->click();
            data->next();
        }
        //
        // Pressed back
        if (this->onClick(pinBtnBack)) {
            //   dbgLn(F("Data back "));
            buzz->click();
            data->back();
        }

        //HoldState state = this->onClick(pinBtnOk);
        if (this->onClick(pinBtnOk)) {
            this->isEdit = !this->isEdit;
            dbgLn(F("Data save "));
            buzz->save();
            data->save();
        }
        /*
            if (Draw::Tick == state) {
              this->isEdit = !this->isEdit;
              // exit?
            }
            */
    }

    //
    // Controls the display suspend
    void suspendDisplay() {
        //
        // Turn off the display
        if (stopDisplay.isExpired()) {

            //
            // When display sleep
            read->stopWorkRead();  // Stop fast read


            this->displayOn = false;
            this->isEdit = false;  // Close the edit menu
            this->cursor = 0;      // Reset the menu
        }

        if (!this->displayOn) {
            lcd.noDisplay();
        } else {
            lcd.display();
        }

        digitalWrite(pinBacklight, this->displayOn);
    }

    /**
     * Wakeup the display
     * @param cursor
     */
    void weakUpDisplay(uint8_t cursor = 0) {
        this->displayOn = true;
        this->cursor = cursor;
        stopDisplay.restart();
        lcd.display();
        digitalWrite(pinBacklight, this->displayOn);
        read->startWorkRead();
    }

    /**
   * Handles the pin 13 led indication when display is suspended
   */
    void handleSleepLed() {
        if (this->displayOn) return;

        if ((sleepLed.isExpired()))
            if (!digitalRead(pinLed)) {
                digitalWrite(pinLed, HIGH);
                sleepLed.start(150, AsyncDelay::MILLIS);
                //    Serial.println("Led on");
            } else {
                digitalWrite(pinLed, LOW);
                sleepLed.start(2000, AsyncDelay::MILLIS);
                //   Serial.println("Led off");
            }
    }

    /**
     * Drops the one-shot latch once the warning is no longer on screen,
     * so the next episode can be shown. While it is latched, repeat
     * warn() calls must not restart the lock or wake the backlight.
     */
    void releaseWarnLatch() {
        if (!this->warnLatched)
            return;

        if (!this->displayOn) {
            this->warnLatched = false;
            this->isWarn = false;
            return;
        }

        if (!this->warnInputLocked() && this->cursor != this->latchedIndex)
            this->warnLatched = false;
    }

    /**
     * Ends the input lock. The warning page stays up until the user
     * leaves it or the idle sleep timer turns the backlight off.
     */
    void handleWarnMenu() {
        if (this->isWarn && this->warnLock.isExpired())
            this->isWarn = false;
    }

    /**
     * Shows a warning once. A repeat of the same page and text, while
     * that warning is still latched, does not buzz, wake, or restart timers.
     */
    void presentWarn(uint8_t index, const String &msg, bool isSoundEnabled) {
        if (this->warnLatched && this->latchedIndex == index && this->latchedMsg == msg)
            return;

        this->warnLatched = true;
        this->latchedIndex = index;
        this->latchedMsg = msg;
        if (msg.length() > 0)
            this->warnMsg = msg;

        this->isWarn = true;
        this->warnLock.start(WarnInteractLock, AsyncDelay::MILLIS);

        if (!this->displayOn) {
            this->weakUpDisplay(index);
        } else {
            this->cursor = index;
            stopDisplay.restart();
            lcd.display();
            digitalWrite(pinBacklight, HIGH);
        }

        if (isSoundEnabled)
            buzz->warn();
    }

    void handleDebug() {

        cmd.set(F("menu"), this->cursor);
        uint8_t tmp;

        if (cmd.set(F("display"), tmp)) {
            if (tmp == 1) this->weakUpDisplay();
            else this->suspendDisplay();
        }

        if (cmd.set(F("warn"), tmp)) this->warn(tmp);


    }


public:

    Draw(Read *rd, Buzz *tn)
            : read(rd), buzz(tn) {
    }

    bool isEditing() {
        return this->isEdit;
    }

    void noEdit() {
        this->isEdit = false;
    }

    //
    // Toggle pump state on click
    void pump(Pump *pump, Pump *stop) {
        this->isEdit = true;

        if (this->onClick(pinBtnOk) || this->onClick(pinBtnNext) || this->onClick(pinBtnBack)) {
            this->isEdit = false;
            this->cursor = 0;
        }

        if (this->onClick(pump->getBtn())) {
            if (pump->getPin() == pinMainPump && !pump->isOn() &&
                defrost::mainPumpStartBlocked(read->wellWareSnap())) {
                this->warn(MenuWarn_Rule, String(F("Pump too cold!  ")));
                return;
            }
            pump->clearTerminate();   // As human interaction is made, we will clear terminate.
            pump->toggle();  // Pass overwrite state

            if (stop->isOn())
                stop->setOn(false);

            dbg(F("Activated pump pin: "));
            dbg(pump->getPin());
            dbg(F(" / state: "));
            dbg(pump->isOn());
            dbgLn();
            this->cursor = 0;
            this->isEdit = false;
            buzz->save();
        }
    }

    //
    // Setup the menu
    void begin() {

        // refreshRate.start(timeRefresh, AsyncDelay::MILLIS);
        stopDisplay.start(SuspendDisplayTime, AsyncDelay::MILLIS);

        //
        // Define simple joystick pins
        pinMode(pinBtnNext, INPUT_PULLUP);
        pinMode(pinBtnBack, INPUT_PULLUP);
        pinMode(pinBtnOk, INPUT_PULLUP);

        //
        // Instant pump buttons
        pinMode(pinBtnWell, INPUT_PULLUP);
        pinMode(pinBtnMain, INPUT_PULLUP);

        //
        // Pin leds
        pinMode(pinLedWell, OUTPUT);
        pinMode(pinLedMain, OUTPUT);
        pinMode(pinLedBeat, OUTPUT);

        //
        // Display backlight
        pinMode(pinBacklight, OUTPUT);
        digitalWrite(pinBacklight, HIGH);

        digitalWrite(pinLedWell, LOW);
        digitalWrite(pinLedMain, LOW);
        digitalWrite(pinLedBeat, LOW);
        delay(200);

        digitalWrite(pinLedWell, HIGH);
        digitalWrite(pinLedMain, HIGH);
        digitalWrite(pinLedBeat, HIGH);
    }

    //
    // Drawse the menu and handles the inputs
    void menu(Menu *mn) {
        this->handleDebug();
        this->homeOptions();
        this->input();


        this->isDraw = false;
        mn->draw(this);


        this->suspendDisplay();
        this->handleSleepLed();
        this->handleWarnMenu();
        this->releaseWarnLatch();
    }

    uint8_t getCursor() {
        return this->cursor;
    }

    void overwriteCurosr(uint8_t cursor){
        this->cursor = cursor;
    }

    /**
       * Notification handler
       * @param index
       * @param isSoundEnabled
       */
    void warn(uint8_t index, bool isSoundEnabled = true) {
        this->presentWarn(index, String(), isSoundEnabled);
    }

    /**
       * Warns with message string
       * @param index
       * @param msg
       */
    void warn(uint8_t index, String msg) {
        if (msg.length() == 0)
            return;
        this->presentWarn(index, msg, true);
    }

    String getWarnMsg() {
        //  Serial.println(this->warnMsg);
        return this->warnMsg;
    }

    void resetCursor() {
        this->cursor = 0;
    }

    bool isDisplayOn() {
        return this->displayOn;
    }
};

#endif
