#include "actuator_stubs/Arduino.h"
#include "actuator_stubs/EEPROM.h"
#include "actuator_stubs/avr/io.h"
#include <cassert>

FakeSerial Serial;
FakeEEPROM EEPROM;
FakeUsart USART0;
FakeReset RSTCTRL;
static unsigned long now;
static std::vector<std::pair<unsigned long, uint8_t>> valveWrites;
unsigned long millis() { return now; }
void delay(unsigned long duration) { now += duration; }
void delayMicroseconds(unsigned int) {}
void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t pin, uint8_t value) {
  if (pin == PIN_PA4) valveWrites.emplace_back(now, value);
}
int digitalRead(uint8_t) { return HIGH; }

#define ANDRUINO_UART_BOOT 1
#define ANDRUINO_UART_NODE_ADDRESS 1
#include "../andruino/attiny1614/DRV8871AS5600Node1/DRV8871AS5600Node1.ino"

int main() {
  char pulse[] = "VALVE PULSE 100";
  handleCommand(pulse);
  assert(valveWrites.size() == 2);
  assert(valveWrites[0].second == HIGH && valveWrites[1].second == LOW);
  assert(valveWrites[1].first - valveWrites[0].first == 100);
  assert(!valveOn);
  assert(Serial.output == "NODE 1 VALVE PULSE DONE MS 100\n");

  valveWrites.clear();
  Serial.output.clear();
  char invalid[] = "VALVE PULSE 1001";
  handleCommand(invalid);
  assert(valveWrites.empty());
  assert(Serial.output == "NODE 1 ERR PULSE DURATION\n");

  Serial.output.clear();
  motorDirection = MOTOR_FORWARD;
  char busy[] = "VALVE PULSE 100";
  handleCommand(busy);
  assert(valveWrites.empty());
  assert(Serial.output == "NODE 1 ERR BUSY\n");

  motorDirection = MOTOR_OFF;
  Serial.output.clear();
  char extra[] = "VALVE PULSE 100 EXTRA";
  handleCommand(extra);
  assert(valveWrites.empty());
  assert(Serial.output == "NODE 1 ERR PULSE DURATION\n");

  Serial.output.clear();
  Serial.input = "1X VALVE PULSE 100\n 1\n";
  Serial.position = 0;
  loop();
  assert(valveWrites.empty());
  assert(Serial.output.empty());

  valveOn = true;
  Serial.output.clear();
  char boot[] = "BOOT";
  handleCommand(boot);
  assert(Serial.output == "NODE 1 ERR STOP OUTPUTS FIRST\n");
  assert(RSTCTRL.SWRR == 0);
}
