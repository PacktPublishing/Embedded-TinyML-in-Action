#pragma once

#include <stdint.h>

#include "pipeline_config.h"
#include "sample_cleaner.h"

// Compact description of one window, passed to the detector.
struct FeatureVector {
  static constexpr uint8_t SIZE = 13;
  float values[SIZE] = {};
};

// Feature order in FeatureVector::values.
enum Feature : uint8_t {
  T_MEAN = 0,
  T_STD,
  T_MIN,
  T_MAX,
  T_SLOPE,
  RH_MEAN,
  RH_STD,
  RH_MIN,
  RH_MAX,
  RH_SLOPE,
  HELD_FRACTION,
  HOUR_SIN,
  HOUR_COS,
};

// Running sums for one channel. Values are integer tenths, so
// every sum is exact and can be updated forever without drift.
struct ChannelSums {
  int32_t sum = 0;
  int32_t sumSquares = 0;
  int32_t sumIndexed =
      0;  // sum of (position in window * value)
};

// Sliding window over cleaned samples with incremental
// features.
class WindowFeatureExtractor {
 public:
  static constexpr uint8_t N = PipelineConfig::WINDOW_SAMPLES;

  // Adds one sample. Returns true when a full window is ready
  // (every HOP_SAMPLES samples once the window has filled).
  bool push(const CleanSample &sample);

  // Features from the running sums (fast path).
  void features(float hourOfDay, FeatureVector &out) const;

  // Features recomputed from the stored samples (reference
  // path, used to check the fast path).
  void recompute(float hourOfDay, FeatureVector &out) const;

  uint8_t count() const { return count_; }

 private:
  void addChannel(ChannelSums &s, int16_t *ring, int16_t value);
  void channelFeatures(const ChannelSums &s,
                       const int16_t *ring, float *out) const;

  int16_t temperature_[N] = {};
  int16_t humidity_[N] = {};
  uint8_t held_[N] = {};
  uint8_t head_ = 0;  // index of the oldest sample
  uint8_t count_ = 0;
  uint8_t heldCount_ = 0;
  uint8_t sinceReady_ = 0;
  ChannelSums tSums_;
  ChannelSums rhSums_;
};
