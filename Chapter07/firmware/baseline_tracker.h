#pragma once

#include <stdint.h>

// Learns the normal A-B probe offset during commissioning and then tracks it
// slowly. Tracking is gated: only windows judged normal, with a small
// disagreement, are allowed to move the baseline. This keeps slow, legitimate
// change from accumulating as false alarms without letting a drifting probe
// redefine what normal looks like.
enum class OffsetTracking : uint8_t { Fixed = 0, Gated, Ungated };

class BaselineTracker {
 public:
  explicit BaselineTracker(OffsetTracking mode = OffsetTracking::Gated)
      : mode_(mode) {}

  void reset();
  bool commissioned() const { return commissioned_; }
  float offsetC() const { return offset_; }

  // Called once per completed window with the raw mean(A - B).
  void commissioningWindow(float rawMeanDifferenceC);
  void update(float rawMeanDifferenceC, bool windowJudgedNormal);

 private:
  OffsetTracking mode_;
  bool commissioned_ = false;
  uint8_t windows_ = 0;
  float sum_ = 0.0f;
  float offset_ = 0.0f;
};
