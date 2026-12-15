#include <cassert>
#include <cmath>
#include <iostream>

#include "../firmware/vibration_features.h"

namespace {
bool near(float a, float b, float tol) { return std::fabs(a - b) < tol; }
}

int main() {
  // A pure 25 Hz sine of 0.05 g on every axis.
  const float speed = 25.0f, amplitude = 0.05f;
  StreamingFeatures features;
  features.begin(speed);
  for (size_t i = 0; i < VibrationConfig::WINDOW_SAMPLES; ++i) {
    const float t = i / VibrationConfig::SAMPLE_RATE_HZ;
    const float v = amplitude * std::sin(6.28318531f * speed * t);
    features.add({v, v, v});
  }
  assert(features.complete());
  const FeatureVector f = features.compute();

  assert(near(std::exp(f.values[0]), amplitude / std::sqrt(2.0f), 0.002f));  // RMS
  assert(near(std::exp(f.values[3]), amplitude, 0.002f));                    // 1x amplitude
  assert(std::exp(f.values[6]) < 0.002f);                                    // no 2x
  assert(near(std::exp(f.values[9]), 1.5f, 0.05f));                          // sine kurtosis
  assert(std::exp(f.values[15]) < 0.005f);                                   // no 0.5x

  // The first difference of a sine at frequency f has RMS 2 sin(pi f / fs) A / sqrt(2).
  const float expectedHf = 2.0f * std::sin(3.14159265f * speed / VibrationConfig::SAMPLE_RATE_HZ) *
                           amplitude / std::sqrt(2.0f);
  assert(near(std::exp(f.values[12]), expectedHf, 0.0005f));

  std::cout << "PASS: streaming features for amplitude, harmonics, kurtosis, and high-frequency energy\n";
  return 0;
}
