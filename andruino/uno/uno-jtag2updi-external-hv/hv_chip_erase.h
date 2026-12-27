#ifndef HV_CHIP_ERASE_H
#define HV_CHIP_ERASE_H

#include <stdint.h>

namespace HvChipErase {
enum Result {
  Complete,
  KeyNoResponse,
  KeyRejected,
  StatusNoResponse,
  StatusTimeout
};

template <typename IO>
Result run(IO &io) {
  io.sendEraseKey();
  io.pause();
  io.disableContentionDetection();
  io.pause();
  io.sendProgrammingKey();
  io.pause();

  uint8_t status;
  if (!io.readKeyStatus(status)) return KeyNoResponse;
  if ((status & 0x18) != 0x18) return KeyRejected;

  io.assertReset();
  io.pause();
  bool responded = false;
  for (uint8_t attempt = 0; attempt < 10; ++attempt) {
    io.releaseReset();
    io.pause();
    if (io.readSystemStatus(status)) {
      responded = true;
      if ((status & 0x01) == 0 && (status & 0x0a) != 0) return Complete;
    }
    io.waitRetry();
  }
  return responded ? StatusTimeout : StatusNoResponse;
}

template <typename IO>
Result runWithoutKeyStatus(IO &io) {
  io.sendEraseKey();
  io.pause();
  io.disableContentionDetection();
  io.pause();
  io.sendProgrammingKey();
  io.pause();
  io.assertReset();
  io.pause();
  bool responded = false;
  for (uint8_t attempt = 0; attempt < 10; ++attempt) {
    io.releaseReset();
    io.pause();
    uint8_t status;
    if (io.readSystemStatus(status)) {
      responded = true;
      if ((status & 0x01) == 0 && (status & 0x0a) != 0) return Complete;
    }
    io.waitRetry();
  }
  return responded ? StatusTimeout : StatusNoResponse;
}
}

#endif
