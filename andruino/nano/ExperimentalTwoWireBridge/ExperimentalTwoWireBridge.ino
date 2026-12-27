// Experimental bridge; do not install on the verified control-bus master.
#include <SoftwareSerial.h>

namespace {
SoftwareSerial nodes(6, 5);
char hostLine[64];
char nodeLine[121];
uint8_t hostLength = 0;
bool hostOverflow = false;

void forwardLine() {
  if (hostOverflow || hostLength == 0) {
    Serial.println(F("ERR invalid command"));
    return;
  }
  hostLine[hostLength] = '\0';
  while (nodes.available()) nodes.read();
  nodes.println(hostLine);
  nodes.flush();
  uint8_t length = 0;
  bool overflow = false;
  const unsigned long started = millis();
  while (millis() - started < 1800) {
    if (!nodes.available()) continue;
    const char c = (char)nodes.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (overflow || length == 0) {
        Serial.println(F("ERR invalid node response"));
        return;
      }
      nodeLine[length] = '\0';
      Serial.println(nodeLine);
      return;
    }
    if (c < ' ' || c > '~' || length >= sizeof(nodeLine) - 1) overflow = true;
    else nodeLine[length++] = c;
  }
  Serial.println(F("ERR node response timeout"));
}
}

void setup() {
  Serial.begin(19200);
  nodes.begin(2400);
}

void loop() {
  while (Serial.available()) {
    const char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      forwardLine();
      hostLength = 0;
      hostOverflow = false;
    } else if (c < ' ' || c > '~' || hostLength >= sizeof(hostLine) - 1) {
      hostOverflow = true;
    } else {
      hostLine[hostLength++] = c;
    }
  }
}
