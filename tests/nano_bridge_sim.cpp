#include "bridge_stubs/SoftwareSerial.h"

#include <cassert>
#include <cstring>

FakeHostSerial Serial;
unsigned long millis() {
  static unsigned long now = 0;
  return now++;
}

#include "../andruino/nano/ExperimentalTwoWireBridge/ExperimentalTwoWireBridge.ino"

int main() {
  strcpy(hostLine, "1 STATUS");
  hostLength = 8;
  nodes.nextResponse =
      "NODE 1 STATUS MOTOR FORWARD VALVE OFF ENCODER -1234567 UPDI ENABLED "
      "MOTION MOVING TARGET -1234567 ANGLE 4095\n";
  forwardLine();
  assert(nodes.sent == "1 STATUS");
  assert(Serial.output.back() == nodes.nextResponse.substr(0, nodes.nextResponse.size() - 1));

  nodes.nextResponse = std::string(120, 'A') + "\n";
  forwardLine();
  assert(Serial.output.back() == std::string(120, 'A'));

  nodes.nextResponse = std::string(121, 'A') + "\n";
  forwardLine();
  assert(Serial.output.back() == "ERR invalid node response");
  return 0;
}
