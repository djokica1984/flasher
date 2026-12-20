const uint8_t blinkPins[] = {
  PIN_PA1, PIN_PA2, PIN_PA3, PIN_PA4, PIN_PA5, PIN_PA6, PIN_PA7,
  PIN_PB0, PIN_PB1, PIN_PB2, PIN_PB3
};
const size_t blinkPinCount = sizeof(blinkPins) / sizeof(blinkPins[0]);
const unsigned long halfPeriodMs = 200;

void setAllPins(uint8_t level) {
  for (size_t i = 0; i < blinkPinCount; ++i) {
    digitalWrite(blinkPins[i], level);
  }
}

void setup() {
  for (size_t i = 0; i < blinkPinCount; ++i) {
    digitalWrite(blinkPins[i], LOW);
    pinMode(blinkPins[i], OUTPUT);
  }
}

void loop() {
  setAllPins(HIGH);
  delay(halfPeriodMs);
  setAllPins(LOW);
  delay(halfPeriodMs);
}
