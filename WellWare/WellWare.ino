// Well-tank temperature probe. Shares the ultrasonic UART.
// Protocol, pins, and freeze rules: WellWare.md

#include <Arduino.h>

#include "Ntc.h"
#include "Proto.h"

// A0 hood air, A1 bottom water, A2 pump head, A3 outside. A4/A5 unused.
const uint8_t kPins[wellware::TEMP_SLOTS] = {A0, A1, A2, A3};

int16_t measureSlot(uint8_t pin) {
  long total = 0;
  for (uint8_t sample = 0; sample < 4; ++sample)
    total += analogRead(pin);
  return wellware::ntcDeci(static_cast<int>(total / 4));
}

uint8_t connectedMask() {
  uint8_t mask = 0;
  for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot) {
    if (!wellware::ntcRawMissing(analogRead(kPins[slot])))
      mask = static_cast<uint8_t>(mask | (1u << slot));
  }
  return mask;
}

// Hardware USART TX is PD1. Release it so the ultrasonic sensor can drive
// the Mega's RX (pin 15). See WellWare.md.
void releaseTx() {
  Serial.flush();
#if defined(__AVR_ATmega8__)
  UCSRB &= static_cast<uint8_t>(~_BV(TXEN));
  DDRD &= static_cast<uint8_t>(~_BV(PD1));
  PORTD &= static_cast<uint8_t>(~_BV(PD1));
#endif
}

void claimTx() {
#if defined(__AVR_ATmega8__)
  DDRD |= _BV(PD1);
  UCSRB |= _BV(TXEN);
#endif
}

void sendFrame(const uint8_t *bytes, uint8_t count) {
  claimTx();
  Serial.write(bytes, count);
  releaseTx();
}

void sendHello() {
  uint8_t frame[wellware::HELLO_LEN];
  wellware::writeHello(connectedMask(), frame);
  sendFrame(frame, wellware::HELLO_LEN);
}

void sendTemps() {
  int16_t temps[wellware::TEMP_SLOTS];
  for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot)
    temps[slot] = measureSlot(kPins[slot]);
  uint8_t frame[wellware::TEMP_LEN];
  wellware::writeTemps(temps, frame);
  sendFrame(frame, wellware::TEMP_LEN);
}

void setup() {
  Serial.begin(9600);
  analogRead(A0);

  // Repeated so the Mega can catch it during its own startup. WellWare.md.
  const unsigned long gapsMs[] = {0, 400, 1200};
  const unsigned long started = millis();
  for (uint8_t step = 0; step < 3; ++step) {
    while (static_cast<unsigned long>(millis() - started) < gapsMs[step]) {
    }
    sendHello();
  }
}

void loop() {
  if (!Serial.available())
    return;
  const uint8_t cmd = static_cast<uint8_t>(Serial.read());
  // 0x01 / 0x00 / 0x55 belong to the ultrasonic module. Ignore them.
  if (cmd == wellware::ASK)
    sendTemps();
}
