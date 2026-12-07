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

// Show the latest sample at once. After it has stayed within 0.5 °C for
// 120 s, report a smoothed value and mark that channel settled.
const float kSettleBandC = 0.5f;
const unsigned long kSettleMs = 120000;
const unsigned long kSampleMs = 1000;
const uint8_t kMissesBeforeDrop = 3;

struct Settle {
  float anchor = 0.0f;
  float smooth = 0.0f;
  unsigned long since = 0;
  uint8_t misses = 0;
  bool armed = false;
  bool ready = false;
  int16_t published = wellware::TEMP_MISSING;
};

Settle settle[wellware::TEMP_SLOTS];
unsigned long lastSampleMs = 0;

int16_t deciFromC(float celsius) {
  const int scaled =
      static_cast<int>(celsius * 10.0f + (celsius >= 0.0f ? 0.5f : -0.5f));
  if (scaled < -400 || scaled > 1000)
    return wellware::TEMP_MISSING;
  return static_cast<int16_t>(scaled);
}

// The first conversion after a channel change still holds the previous
// pin. Water is read after the pump, so that leftover sample was enough
// to keep water outside the 0.5 °C band whenever the other sensors were
// connected. Discard it, then average.
int readChannel(uint8_t pin) {
  analogRead(pin);
  long total = 0;
  for (uint8_t sample = 0; sample < 4; ++sample)
    total += analogRead(pin);
  return static_cast<int>(total / 4);
}

void forgetSlot(Settle &state) {
  if (state.misses < kMissesBeforeDrop)
    state.misses++;
  if (state.misses >= kMissesBeforeDrop)
    state = Settle();
}

void sampleTemps() {
  const unsigned long now = millis();
  if (lastSampleMs != 0 &&
      static_cast<unsigned long>(now - lastSampleMs) < kSampleMs)
    return;
  lastSampleMs = now;

  for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot) {
    Settle &state = settle[slot];
    const int raw = readChannel(kPins[slot]);
    const int16_t deci = wellware::ntcDeci(raw);
    if (!wellware::tempOk(deci)) {
      forgetSlot(state);
      continue;
    }
    state.misses = 0;
    const float celsius = wellware::ntcCelsius(raw);
    if (!state.armed) {
      state.anchor = celsius;
      state.since = now;
      state.armed = true;
      state.published = deci;
      continue;
    }
    if (!state.ready) {
      state.published = deci;
      const float delta = celsius - state.anchor;
      if (delta > kSettleBandC || delta < -kSettleBandC) {
        state.anchor = celsius;
        state.since = now;
        continue;
      }
      if (static_cast<unsigned long>(now - state.since) >= kSettleMs) {
        state.ready = true;
        state.smooth = state.anchor;
        const int16_t held = deciFromC(state.smooth);
        if (wellware::tempOk(held))
          state.published = held;
      }
      continue;
    }
    state.smooth = state.smooth * 0.7f + celsius * 0.3f;
    const int16_t held = deciFromC(state.smooth);
    if (wellware::tempOk(held))
      state.published = held;
  }
}

int16_t measureSlot(uint8_t slot) { return settle[slot].published; }

uint8_t settledMask() {
  uint8_t mask = 0;
  for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot) {
    if (settle[slot].ready && wellware::tempOk(settle[slot].published))
      mask = static_cast<uint8_t>(mask | (1u << slot));
  }
  return mask;
}

uint8_t connectedMask() {
  uint8_t mask = 0;
  for (uint8_t slot = 0; slot < wellware::TEMP_SLOTS; ++slot) {
    if (!wellware::ntcRawMissing(readChannel(kPins[slot])))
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
  wellware::writeTemps(temps, frame, settledMask());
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

