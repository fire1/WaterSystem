//
// Created by fire1 on 2024-03-18.
//

#ifndef Heat_h
#define Heat_h

#include "Glob.h"

// SSR heatsink, Mega pin A9. MF52AT from the pin to ground, 5 kΩ from 5 V
// to the pin. This reading is only for the pump SSRs and their fan.
// The well-tank sensors use a different curve.
//
// Steinhart–Hart coefficients are the MF52 datasheet values.
// cfK, 2.5 mW/°C, takes off self-heating. The result is then shifted by
// −10 °C, the offset this board was checked with: ADC 553 is 27 °C,
// ADC 493 is 33 °C. Fan from 40 °C (ADC 423), alarm at 80 °C (ADC 157),
// both pumps off at 90 °C (ADC 121).
const int Rc = 5000;
const int Vcc = 5;
const float cfA = 1.11492089e-3;
const float cfB = 2.372075385e-4;
const float cfC = 6.954079529e-8;
const float cfK = 2.5;


class Heat {
private:

    Buzz *buzz;
    float heat = 0;
    uint8_t fan = 0;

    bool isAlarmOn = false;
    bool alarmAnnounced = false;
    bool isReading = true;
    bool isHandle = true;

    const uint8_t edgeWorkingTemp = stopMaxTemp - 10;

    struct Temperature {
        int summary = 0;
        int index = 0;
        int mean;
    } TempRead;

public:
    Heat(Buzz *bz) : buzz(bz) {

    }

    /**
     * Handle the display
     * @param dr
     */
    void warn(DrawInterface *dr) {
        if (!this->isAlarmOn) {
            this->alarmAnnounced = false;
            return;
        }
        if (this->alarmAnnounced)
            return;

        this->alarmAnnounced = true;
        dr->warn(MenuWarn_Heat, false);
    }

    void begin() {
        //
        // Pin 2 timer 3 setup the speed
        TCCR3B = TCCR3B & B11111000 | B00000100;   //  122.55 Hz
        pinMode(pinTmpRss, INPUT);
        pinMode(pinFanSsr, OUTPUT);
        analogWrite(pinFanSsr, 255);
        delay(400);
    }

    void loop() {
        this->debug();
        if (spanSm.active()) {
            if (this->isReading) this->read();
            if (this->isHandle) this->handle();
        }


    }

    //
    // Public access info
    //

    float getTemperature() {
        return this->heat;
    }

    void setHeat(float value) {
        this->heat = value;
        this->handle();
    }


    void setFan(uint8_t pwm) {
        this->fan = pwm;
        this->handle();
    }


    uint8_t getFanSpeed() {
        return this->fan;
    }

private:
    /**
     * Read the sensor
     */
    void read() {
        if (TempRead.index <= TempSampleReads) {
            TempRead.summary += analogRead(pinTmpRss);
            TempRead.index++;
        }

        if (TempRead.index < TempSampleReads) return;


        TempRead.mean = TempRead.summary / TempRead.index;
        TempRead.index = 1;
        TempRead.summary = TempRead.mean;



        this->heat = calculate_mf52(TempRead.mean);
    }

    /**
     * Debug info for heat class
     */
    void debug() {

        //
        // Debug fan speed
        if (cmd.set(F("cool"), this->fan,F("Overwrite the fan speed."))) {
            this->isHandle = false;
            analogWrite(pinFanSsr, this->fan);
        }
        //
        // Set debug temperature
        if (cmd.set(F("heat"), this->heat, F("Overwrites SSR temperature."))) this->isReading = false;

        //
        // Second set debug temperature
        if (cmd.set(F("mean"), TempRead.mean, F("Overwrites raw mean temperature."))) this->isReading = false;

        //
        // Show internal values for cooling fan / SSR heat.
        if (cmd.show(F("cool"),  F("Shows fan speed PWM."))) cmd.print(F("Cool:"), this->fan);
        if (cmd.show(F("heat"), F("SSR heatsink temperature in C."))) cmd.print(F("Heat C:"), this->heat);
        if (cmd.show(F("mf52"), F("Averaged A9 reading and the MF52 temperature in C."))){
            cmd.print(F("ADC mean: "), TempRead.mean);
            cmd.print(F("MF52 C: "), calculate_mf52(TempRead.mean));
        }
    }


    // ADC 0 is a shorted NTC. Report it hot so the pumps still stop.
    // A normal reading uses the 5 kΩ divider and the constants above.
    float calculate_mf52(int raw) {
        if (raw < 1)
            return 150.0f;

        float V = float(raw) / 1024 * Vcc;
        float R = (Rc * V) / (Vcc - V);
        float logR = log(R);
        float R_th = 1.0 / (cfA + cfB * logR + cfC * logR * logR * logR);
        float kelvin = R_th - V * V / (cfK * R) * 1000;
        float celsius = kelvin - 273.15;
        return celsius - 10;
    }

    /**
     * Handle temperature and control the fan
     */
    void handle() {
        if (this->heat >= stopMaxTemp) {
            if (spanLg.active())
                Serial.println(F("Warning: Overeating temperature for  SSR!"));

            ctrlMain.setOn(false);
            ctrlWell.setOn(false);
        }

        this->isAlarmOn = (this->heat >= this->edgeWorkingTemp);

        if (this->isAlarmOn && spanMd.active()) {
            buzz->alarm();
        }
        int pwm;

        if (this->heat > 40 && this->heat < 75) {
            pwm = map(this->heat, 40, 75, 5, 50);  // map temp over pwm with thresholds
        } else
            pwm = map(this->heat, 75, edgeWorkingTemp, 50, 255);  // map temp over pwm with thresholds
        //ww
        // Set end points
        if (pwm < 5) pwm = 0;
        if (pwm > 254) pwm = 254;

        this->fan = (uint8_t) pwm;

        if (pwm == 0) {
            digitalWrite(pinFanSsr, LOW);
            return;
        }
        analogWrite(pinFanSsr, this->fan);

    }
};

#endif
