#ifndef HV_POWER_POLICY_H
#define HV_POWER_POLICY_H

class HvPowerPolicy {
 public:
  void recoveryStarted() { pending_ = true; }
  void fuseWritten() { pending_ = true; cycle_ = true; }
  bool pending() const { return pending_; }
  bool finish() {
    const bool cycle = pending_ && cycle_;
    clear();
    return cycle;
  }
  void clear() { pending_ = false; cycle_ = false; }

 private:
  bool pending_ = false;
  bool cycle_ = false;
};

#endif
