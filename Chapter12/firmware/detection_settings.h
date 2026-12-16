#pragma once

#include <stdint.h>

// The values that decide when a window is flagged. They start
// as the Chapter 5 factory values and change when the device
// recalibrates, when the server sends new thresholds, or when a
// new model is installed.
struct DetectionSettings {
  float aeThreshold;
  float tMin, tMax;  // range threshold on the window means
  float rhMin, rhMax;
};

// Limits set by the grower. Learned settings must stay inside
// them, so learning can never hide conditions that harm the
// crop.
namespace SafetyEnvelope {
constexpr float T_MIN = 10.0f, T_MAX = 35.0f;
constexpr float RH_MIN = 30.0f, RH_MAX = 95.0f;
}  // namespace SafetyEnvelope

DetectionSettings factorySettings();
DetectionSettings clampToEnvelope(DetectionSettings s);
