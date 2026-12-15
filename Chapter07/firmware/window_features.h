#pragma once

#include <stddef.h>
#include <stdint.h>

#include "monitor_config.h"

constexpr size_t FEATURE_COUNT = 7;

struct WindowFeatureVector {
  // 0 invalid_fraction       share of implausible readings across both probes
  // 1 disagreement_c         |mean(A - B) - commissioned offset|
  // 2 disagreement_std_c     variation of A - B inside the window
  // 3 slope_c_per_window     trend of the probe average over the window
  // 4 max_step_c             largest sample-to-sample change on either probe
  // 5 activity_ratio         min(std A, std B) / max(std A, std B)
  // 6 level_deviation_c      mean probe average minus the setpoint
  float values[FEATURE_COUNT] = {};
  float rawMeanDifferenceC = 0.0f;  // mean(A - B) before offset correction
  bool pairedDataAvailable = false;
};

// Collects one observation window of paired probe readings and reduces it
// to the seven features used by the classifier.
class WindowFeatures {
 public:
  void reset();
  void add(float readingA, bool validA, float readingB, bool validB);
  bool complete() const { return count_ >= MonitorConfig::WINDOW_SAMPLES; }
  size_t count() const { return count_; }

  WindowFeatureVector compute(float commissionedOffsetC) const;

 private:
  float a_[MonitorConfig::WINDOW_SAMPLES] = {};
  float b_[MonitorConfig::WINDOW_SAMPLES] = {};
  bool validA_[MonitorConfig::WINDOW_SAMPLES] = {};
  bool validB_[MonitorConfig::WINDOW_SAMPLES] = {};
  size_t count_ = 0;
};
