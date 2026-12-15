#pragma once

#include <stddef.h>
#include <stdint.h>

// Settings shared by the firmware, the host-side laboratory, and the tests.
namespace VibrationConfig {

// A three-axis MEMS accelerometer sampled at 1,600 Hz. One observation
// window of 512 samples per axis covers 0.32 seconds of vibration.
constexpr float SAMPLE_RATE_HZ = 1600.0f;
constexpr size_t WINDOW_SAMPLES = 512;
constexpr size_t AXES = 3;  // x: radial horizontal, y: radial vertical, z: axial

// Sixteen features describe each window (see vibration_features.h).
constexpr size_t FEATURE_COUNT = 16;

// The node wakes once a minute to capture and score one window.
constexpr uint32_t WINDOWS_PER_DAY = 1440;

// An anomaly is confirmed only after this many consecutive windows score
// above the threshold.
constexpr uint8_t CONFIRMATION_WINDOWS = 2;

// Floor applied before taking logarithms of amplitude features.
constexpr float LOG_FLOOR = 1e-4f;

}  // namespace VibrationConfig
