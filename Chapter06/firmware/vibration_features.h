#pragma once

#include <stddef.h>
#include <stdint.h>

#include "motor_vibration_sim.h"
#include "vibration_config.h"

// Feature order used by the model:
//   0-2   ln RMS              x, y, z
//   3-5   ln 1x amplitude     x, y, z
//   6-8   ln 2x amplitude     x, y, z
//   9-11  ln kurtosis         x, y, z
//   12-14 ln high-frequency RMS (first difference)  x, y, z
//   15    ln 0.5x amplitude   y
struct FeatureVector {
  float values[VibrationConfig::FEATURE_COUNT] = {};
};

const char *featureName(size_t index);

// Computes the window features one sample at a time.
//
// Nothing is buffered: each axis keeps running moment sums, a first-difference
// energy sum, and Goertzel filters tuned to 1x and 2x shaft speed (plus 0.5x
// on the vertical axis). The whole state is a few hundred bytes, compared
// with 6 KB for a buffered 512 x 3 float window.
class StreamingFeatures {
 public:
  // Starts a new window, tuning the Goertzel filters to the shaft speed.
  void begin(float shaftSpeedHz);
  void add(const VibrationSample &sample);
  bool complete() const { return count_ >= VibrationConfig::WINDOW_SAMPLES; }
  FeatureVector compute() const;

 private:
  struct Goertzel {
    float coeff = 0.0f;
    float s1 = 0.0f;
    float s2 = 0.0f;
    void tune(float frequencyHz);
    void push(float value);
    float amplitude(float windowSum) const;
  };

  struct Axis {
    float sum1 = 0.0f, sum2 = 0.0f, sum3 = 0.0f, sum4 = 0.0f;
    float diffSq = 0.0f;
    float previous = 0.0f;
    Goertzel order1;
    Goertzel order2;
  };

  void addAxis(Axis &axis, float value, float hann);

  Axis axes_[VibrationConfig::AXES];
  Goertzel halfOrderY_;
  float hannSum_ = 0.0f;
  size_t count_ = 0;
};

// Reference implementation that stores the whole window first, as a
// conventional pipeline would. Used by the tests to confirm that the
// streaming version produces the same features.
FeatureVector computeBufferedFeatures(const VibrationSample *window,
                                      size_t count, float shaftSpeedHz);
