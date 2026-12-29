#define ALL

void setup() {
  pinMode(PIN_PA4, OUTPUT);
#ifdef ALL
  pinMode(PIN_PA5, OUTPUT);
  pinMode(PIN_PA6, OUTPUT);
  pinMode(PIN_PA7, OUTPUT);
#endif
}

void loop() {
  digitalWrite(PIN_PA4, HIGH);
#ifdef ALL
  digitalWrite(PIN_PA5, HIGH);
  digitalWrite(PIN_PA6, HIGH);
  digitalWrite(PIN_PA7, HIGH);
#endif
  delay(200);
  digitalWrite(PIN_PA4, LOW);
#ifdef ALL
  digitalWrite(PIN_PA5, LOW);
  digitalWrite(PIN_PA6, LOW);
  digitalWrite(PIN_PA7, LOW);
#endif
  delay(200);
}
