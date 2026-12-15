#include "probe_rules.h"

#include <math.h>

#include "monitor_config.h"

bool ProbeRules::plausible(float readingC) {
  if (readingC == MonitorConfig::DISCONNECTED_C) return false;
  if (readingC == MonitorConfig::POWER_ON_RESET_C) return false;
  return readingC >= MonitorConfig::MIN_PLAUSIBLE_C &&
         readingC <= MonitorConfig::MAX_PLAUSIBLE_C;
}

void ProbeRules::reset() {
  state_ = ProbeRuleState{};
  haveLastValid_ = false;
  lastValid_ = 0.0f;
}

ProbeRuleState ProbeRules::update(float readingC) {
  state_.valid = plausible(readingC);
  state_.spike = false;

  if (!state_.valid) {
    if (state_.consecutiveInvalid < UINT16_MAX) {
      ++state_.consecutiveInvalid;
    }
    state_.disconnected = state_.consecutiveInvalid >=
                          MonitorConfig::INVALID_SAMPLE_LIMIT;
    return state_;
  }

  state_.consecutiveInvalid = 0;
  state_.disconnected = false;

  if (haveLastValid_) {
    state_.spike = fabsf(readingC - lastValid_) >
                   MonitorConfig::SPIKE_STEP_C;

    if (readingC == lastValid_) {
      if (state_.identicalCount < UINT16_MAX) {
        ++state_.identicalCount;
      }
    } else {
      state_.identicalCount = 0;
    }
  }

  state_.stuck = state_.identicalCount >=
                 MonitorConfig::STUCK_SAMPLE_LIMIT;
  lastValid_ = readingC;
  haveLastValid_ = true;
  return state_;
}
