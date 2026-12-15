#pragma once

#include <stdint.h>

#include "vibration_config.h"

enum class MonitorState : uint8_t {
  Normal,
  AnomalySuspected,
  AnomalyConfirmed,
};

const char *monitorStateName(MonitorState state);

// Turns per-window anomaly scores into a monitor state. A single window
// above the threshold is only suspected; CONFIRMATION_WINDOWS consecutive
// windows confirm it. One window below the threshold returns to normal.
class AnomalyDecision {
 public:
  explicit AnomalyDecision(float threshold) : threshold_(threshold) {}

  MonitorState update(float score);
  MonitorState state() const { return state_; }
  float threshold() const { return threshold_; }

 private:
  float threshold_;
  uint8_t consecutive_ = 0;
  MonitorState state_ = MonitorState::Normal;
};
