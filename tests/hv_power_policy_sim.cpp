#include "../andruino/uno/uno-jtag2updi-external-hv/hv_power_policy.h"

#include <cassert>

int main() {
  HvPowerPolicy power;
  assert(!power.pending());
  power.recoveryStarted();
  assert(power.pending());
  assert(!power.finish());
  assert(!power.pending());

  power.recoveryStarted();
  power.fuseWritten();
  assert(power.finish());
  assert(!power.finish());

  power.fuseWritten();
  assert(power.pending());
  assert(power.finish());

  power.fuseWritten();
  power.clear();
  assert(!power.pending());
  assert(!power.finish());
}
