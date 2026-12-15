#include "baseline_tracker.h"

#include <math.h>

#include "monitor_config.h"

void BaselineTracker::reset() {
  commissioned_ = false;
  windows_ = 0;
  sum_ = 0.0f;
  offset_ = 0.0f;
}

void BaselineTracker::commissioningWindow(float rawMeanDifferenceC) {
  if (commissioned_) return;
  sum_ += rawMeanDifferenceC;
  ++windows_;
  if (windows_ >= MonitorConfig::COMMISSIONING_WINDOWS) {
    offset_ = sum_ / windows_;
    commissioned_ = true;
  }
}

void BaselineTracker::update(float rawMeanDifferenceC, bool windowJudgedNormal) {
  if (!commissioned_ || mode_ == OffsetTracking::Fixed) return;

  const float error = rawMeanDifferenceC - offset_;
  if (mode_ == OffsetTracking::Gated) {
    if (!windowJudgedNormal) return;
    if (fabsf(error) > MonitorConfig::OFFSET_TRACKING_LIMIT_C) {
      return;
    }
  }
  offset_ += MonitorConfig::OFFSET_TRACKING_ALPHA * error;
}
