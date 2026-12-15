#pragma once

#include <stdint.h>

// Immediate per-sample checks for one probe. These rules capture faults
// whose meaning is unambiguous and should not wait for a full window.
struct ProbeRuleState {
  bool valid = false;            // current reading is plausible
  bool disconnected = false;     // too many consecutive invalid readings
  bool spike = false;            // implausible jump since the last valid reading
  bool stuck = false;            // identical readings for too long
  uint16_t consecutiveInvalid = 0;
  uint16_t identicalCount = 0;
};

class ProbeRules {
 public:
  void reset();
  ProbeRuleState update(float readingC);
  const ProbeRuleState &state() const { return state_; }

  static bool plausible(float readingC);

 private:
  ProbeRuleState state_;
  bool haveLastValid_ = false;
  float lastValid_ = 0.0f;
};
