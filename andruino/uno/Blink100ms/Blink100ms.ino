const uint16_t BLINK_HALF_PERIOD_MS = 100;

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
}

void loop() {
  digitalWrite(LED_BUILTIN, HIGH);
  delay(BLINK_HALF_PERIOD_MS);
  digitalWrite(LED_BUILTIN, LOW);
  delay(BLINK_HALF_PERIOD_MS);
}
