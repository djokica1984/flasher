#ifndef TEST_SOFTWARE_SERIAL_H
#define TEST_SOFTWARE_SERIAL_H

#include <cstdint>
#include <string>
#include <vector>

#define F(value) value

struct FakeHostSerial {
  std::vector<std::string> output;
  void begin(unsigned long) {}
  void println(const char *text) { output.emplace_back(text); }
  int available() { return 0; }
  int read() { return -1; }
};

extern FakeHostSerial Serial;
unsigned long millis();

class SoftwareSerial {
 public:
  SoftwareSerial(int, int) {}
  void begin(unsigned long) {}
  int available() { return position < incoming.size(); }
  int read() { return available() ? incoming[position++] : -1; }
  void println(const char *line) {
    sent = line;
    incoming = nextResponse;
    position = 0;
  }
  void flush() {}
  std::string sent;
  std::string nextResponse;
  std::string incoming;
  std::size_t position = 0;
};

#endif
