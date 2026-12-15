#pragma once

#include <stddef.h>
#include <stdint.h>

// Arduino-independent configuration shared by the firmware, the host-side
// dataset generator, and the regression tests.
namespace MonitorConfig {

// One probe sample represents 10 seconds of cold-room time.
constexpr float SAMPLE_PERIOD_S = 10.0f;

// 30 samples = 5 minutes of cold-room time per observation window.
constexpr size_t WINDOW_SAMPLES = 30;

constexpr float SETPOINT_C = 4.0f;

// DS18B20-style sentinel values and plausible operating range.
constexpr float DISCONNECTED_C = -127.0f;
constexpr float POWER_ON_RESET_C = 85.0f;
constexpr float MIN_PLAUSIBLE_C = -30.0f;
constexpr float MAX_PLAUSIBLE_C = 50.0f;

// Immediate rule thresholds.
constexpr uint16_t INVALID_SAMPLE_LIMIT = 3;   // consecutive invalid readings
constexpr float SPIKE_STEP_C = 2.0f;           // change between two samples
constexpr uint16_t STUCK_SAMPLE_LIMIT = 20;    // identical consecutive readings

// Decision policy.
constexpr float MIN_CLASS_CONFIDENCE = 0.60f;
constexpr uint8_t CONFIRMATION_WINDOWS = 2;

// Probe-offset baseline learned at commissioning and tracked slowly.
constexpr uint8_t COMMISSIONING_WINDOWS = 3;
constexpr float OFFSET_TRACKING_ALPHA = 0.05f;
constexpr float OFFSET_TRACKING_LIMIT_C = 0.5f;  // largest disagreement still used for tracking

}  // namespace MonitorConfig
