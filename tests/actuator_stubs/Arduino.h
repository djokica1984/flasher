#ifndef TEST_ARDUINO_H
#define TEST_ARDUINO_H
#include <cstdint>
#include <string>
#include <vector>

class __FlashStringHelper;
#define F(value) reinterpret_cast<const __FlashStringHelper *>(value)
#define LOW 0
#define HIGH 1
#define INPUT 0
#define OUTPUT 1
#define SERIAL_8N1 0
#define SERIAL_RX_ONLY 0
#define PIN_PA1 1
#define PIN_PA2 2
#define PIN_PA4 4
#define PIN_PA5 5
#define PIN_PA6 6
#define PIN_PA7 7
#define PIN_PB0 8
#define PIN_PB1 9
#define PIN_PB2 10

struct FakeSerial {
  std::string output;
  std::string input;
  std::size_t position = 0;
  void begin(unsigned long, int = 0) {}
  void print(const __FlashStringHelper *value) { output += reinterpret_cast<const char *>(value); }
  void print(char value) { output += value; }
  void print(const char *value) { output += value; }
  void print(char *value) { output += value; }
  template <typename T> void print(T value) { output += std::to_string(value); }
  void println() { output += '\n'; }
  void flush() {}
  int available() { return position < input.size(); }
  int read() { return available() ? input[position++] : -1; }
};
extern FakeSerial Serial;
unsigned long millis();
void delay(unsigned long duration);
void delayMicroseconds(unsigned int duration);
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t value);
int digitalRead(uint8_t pin);
#endif
