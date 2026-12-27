#pragma once
#include <cstdint>
struct FakeEEPROM {
  uint8_t value = 0;
  void update(uint8_t, uint8_t byte) { value = byte; }
  uint8_t read(uint8_t) { return value; }
};
extern FakeEEPROM EEPROM;
