#include "anomaly_decision.h"

const char *monitorStateName(MonitorState state) {
  switch (state) {
    case MonitorState::Normal: return "NORMAL";
    case MonitorState::AnomalySuspected: return "ANOMALY SUSPECTED";
    case MonitorState::AnomalyConfirmed: return "ANOMALY CONFIRMED";
  }
  return "UNKNOWN";
}

MonitorState AnomalyDecision::update(float score) {
  if (score > threshold_) {
    if (consecutive_ < 255) ++consecutive_;
  } else {
    consecutive_ = 0;
  }

  if (consecutive_ == 0) {
    state_ = MonitorState::Normal;
  } else if (consecutive_ < VibrationConfig::CONFIRMATION_WINDOWS) {
    state_ = MonitorState::AnomalySuspected;
  } else {
    state_ = MonitorState::AnomalyConfirmed;
  }
  return state_;
}
