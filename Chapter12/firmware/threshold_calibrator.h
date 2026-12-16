#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "detection_settings.h"

// Recomputes the detection settings from the device's own
// recent windows. It keeps one histogram per week of the
// autoencoder score and of the two window means, for the last
// four weeks, in about 2.4 KB. The quantiles are read from the
// histograms, so the device never stores individual windows.
class ThresholdCalibrator {
 public:
  static constexpr uint8_t WEEKS = 4;
  static constexpr uint16_t SCORE_BINS = 96;  // 1e-3 to 10, log
  static constexpr uint16_t T_BINS = 100;     // 0 to 50 C
  static constexpr uint16_t RH_BINS = 100;    // 0 to 100 %RH

  void add(float score, float tMean, float rhMean);
  // Called at the end of each week: computes settings from this
  // week and up to three before it, kept inside the safety
  // envelope, then starts a new week in place of the oldest.
  // Returns false if there were no windows.
  bool endWeek(DetectionSettings &out);
  uint8_t weeksKept() const { return h_.weeksFilled; }
  void clear() { memset(&h_, 0, sizeof(h_)); }

  // Persisted as one block (see persistent_state.h).
  const void *data() const { return &h_; }
  void *data() { return &h_; }
  static constexpr size_t dataSize() { return sizeof(History); }

 private:
  struct History {
    uint16_t score[WEEKS][SCORE_BINS];
    uint16_t t[WEEKS][T_BINS];
    uint16_t rh[WEEKS][RH_BINS];
    uint8_t current;
    uint8_t weeksFilled;  // completed weeks kept
  };
  History h_{};
};
