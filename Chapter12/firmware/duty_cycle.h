#pragma once

#include <stdint.h>

// Enforces a transmit duty cycle in one sub-band: after a
// transmission lasting t, the radio stays silent for
// t * (1 / dutyCycle - 1), so that it never transmits more than
// the allowed fraction of the time. EU868 sub-band M allows 1%.
class DutyCycleLimiter {
 public:
  explicit DutyCycleLimiter(float dutyCycle)
      : factor_(1.0f / dutyCycle - 1.0f) {}

  bool canSend(uint32_t nowMs) const {
    return static_cast<int32_t>(nowMs - nextAllowedMs_) >= 0;
  }
  // Records a transmission that started at nowMs.
  void record(uint32_t nowMs, uint32_t airtimeMs) {
    nextAllowedMs_ = nowMs + airtimeMs +
                     static_cast<uint32_t>(airtimeMs * factor_);
  }
  uint32_t nextAllowedMs() const { return nextAllowedMs_; }

 private:
  float factor_;
  uint32_t nextAllowedMs_ = 0;
};
