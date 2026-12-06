// Well-tank temperature probe. Shares the ultrasonic UART.
// Protocol, pins, and freeze rules: WellWare.md

#include <Arduino.h>

#include "Ntc.h"
#include "Proto.h"

// A0 well water, on a buoy at the surface. A1 outside air.
// A2 main pump. A3–A5 unused.
const uint8_t kPins[wellware::TEMP_SLOTS] = {A0, A1, A2};

// Arduino pin 13 is PB5, DIP pin 19. LED to ground, through a resistor.
// Lit while a byte is received or a frame is sent. TX is still released at once.
const uint8_t kLinkLed = 13;
const unsigned long kLinkLedMs = 80;
unsigned long linkLedOffAt = 0;

// Drop the first two samples, then accept the channel after it has stayed
// within 0.5 °C for 120 s. Until then the slot is reported missing.
const uint8_t kSkipSamples = 2;
const float kSettleBandC = 0.5f;
const unsigned long kSettleMs = 120000;
const unsigned long kSampleMs = 1000;

struct Settle {
  float anchor = 0.0f;
  unsigned long since = 0;
  uint8_t samples = 0;
  bool armed = false;
  bool ready = false;
};

Settle settle[wellware::TEMP_SLOTS];
unsigned long lastSampleMs = 0;

int averagedRaw(uint8_t pin) {
  long total = 0;
  for (uint8_t sample = 0; sample < 4; ++sample)
    total += analogRead(pin);
  return static_cast<int>(total / 4);
}

void sampleTemps() {
  const unsigned long now = millis();
  if (lastSampleMs != 0 &&
      static_cast<unsigned long>(now - lastSampleMs) < kSampleMs)
    return;
  lastSampleMs = now;

  for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot) {
    Settle &state = settle[slot];
    const int raw = averagedRaw(kPins[slot]);
    if (wellware::ntcRawMissing(raw)) {
      state = Settle();
      continue;
    }
    if (state.samples < kSkipSamples) {
      state.samples++;
      continue;
    }
    const float celsius = wellware::ntcCelsius(raw);
    if (!state.armed) {
      state.anchor = celsius;
      state.since = now;
      state.armed = true;
      continue;
    }
    if (state.ready)
      continue;
    const float delta = celsius - state.anchor;
    if (delta > kSettleBandC || delta < -kSettleBandC) {
      state.anchor = celsius;
      state.since = now;
      continue;
    }
    if (static_cast<unsigned long>(now - state.since) >= kSettleMs)
      state.ready = true;
  }
}

int16_t measureSlot(uint8_t slot) {
  if (!settle[slot].ready)
    return wellware::TEMP_MISSING;
  return wellware::ntcDeci(averagedRaw(kPins[slot]));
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
void linkActivity() {
  digitalWrite(kLinkLed, HIGH);
  linkLedOffAt = millis() + kLinkLedMs;
  if (linkLedOffAt == 0)
    linkLedOffAt = 1;
}

void linkLedPoll() {
  if (linkLedOffAt == 0)
    return;
  if (static_cast<long>(millis() - linkLedOffAt) >= 0) {
    digitalWrite(kLinkLed, LOW);
    linkLedOffAt = 0;
  }
}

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
  linkActivity();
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
    temps[slot] = measureSlot(slot);
  uint8_t frame[wellware::TEMP_LEN];
  wellware::writeTemps(temps, frame);
  sendFrame(frame, wellware::TEMP_LEN);
}

void setup() {
#if F_CPU == 4000000L
  // Crystal is 4.332 MHz. Compiled as 4 MHz, 9600 is sent near 10400.
  // 9009 selects divider 55, about 9670 baud, which a 9600 receiver accepts.
  Serial.begin(9009);
#else
  Serial.begin(9600);
#endif
  pinMode(kLinkLed, OUTPUT);
  digitalWrite(kLinkLed, LOW);
  analogRead(A0);

  // Repeated so the Mega can catch it during its own startup. WellWare.md.
  const unsigned long gapsMs[] = {0, 400, 1200};
  const unsigned long started = millis();
  for (uint8_t step = 0; step < 3; ++step) {
    while (static_cast<unsigned long>(millis() - started) < gapsMs[step])
      linkLedPoll();
    sendHello();
  }
}

void loop() {
  linkLedPoll();
  sampleTemps();
  if (!Serial.available())
    return;
  linkActivity();
  const uint8_t cmd = static_cast<uint8_t>(Serial.read());
  // 0x01 / 0x00 / 0x55 belong to the ultrasonic module. Ignore them.
  if (cmd == wellware::ASK)
    sendTemps();
}

