#include "../andruino/uno/uno-jtag2updi-external-hv/hv_chip_erase.h"

#include <cassert>
#include <string>
#include <vector>

struct FakeIo {
  std::string calls;
  bool keyResponds = true;
  uint8_t keyStatus = 0x18;
  std::vector<int> statuses = {0x08};
  unsigned reads = 0;

  void sendEraseKey() { calls += 'E'; }
  void disableContentionDetection() { calls += 'C'; }
  void sendProgrammingKey() { calls += 'P'; }
  void pause() {}
  bool readKeyStatus(uint8_t &status) {
    calls += 'K';
    status = keyStatus;
    return keyResponds;
  }
  void assertReset() { calls += 'A'; }
  void releaseReset() { calls += 'R'; }
  bool readSystemStatus(uint8_t &status) {
    calls += 'S';
    const int value = statuses[reads < statuses.size() ? reads : statuses.size() - 1];
    ++reads;
    status = static_cast<uint8_t>(value);
    return value >= 0;
  }
  void waitRetry() { calls += 'W'; }
};

int main() {
  FakeIo ok;
  ok.statuses = {-1, 0x01, 0x08};
  assert(HvChipErase::run(ok) == HvChipErase::Complete);
  assert(ok.calls == "ECPKARSWRSWRS");

  FakeIo noKey;
  noKey.keyResponds = false;
  assert(HvChipErase::run(noKey) == HvChipErase::KeyNoResponse);
  assert(noKey.calls == "ECPK");

  FakeIo rejected;
  rejected.keyStatus = 0x10;
  assert(HvChipErase::run(rejected) == HvChipErase::KeyRejected);
  assert(rejected.calls == "ECPK");

  FakeIo noResponse;
  noResponse.statuses = {-1};
  assert(HvChipErase::run(noResponse) == HvChipErase::StatusNoResponse);
  assert(noResponse.reads == 10);

  FakeIo locked;
  locked.statuses = {0x01};
  assert(HvChipErase::run(locked) == HvChipErase::StatusTimeout);
  assert(locked.reads == 10);

  FakeIo invalid;
  invalid.statuses = {0x00};
  assert(HvChipErase::run(invalid) == HvChipErase::StatusTimeout);
  assert(invalid.reads == 10);

  FakeIo force;
  force.keyResponds = false;
  force.statuses = {-1, 0x08};
  assert(HvChipErase::runWithoutKeyStatus(force) == HvChipErase::Complete);
  assert(force.calls == "ECPARSWRS");

  FakeIo forceNoResponse;
  forceNoResponse.statuses = {-1};
  assert(HvChipErase::runWithoutKeyStatus(forceNoResponse) == HvChipErase::StatusNoResponse);
  assert(forceNoResponse.calls.substr(0, 5) == "ECPAR");
  assert(forceNoResponse.reads == 10);
}
