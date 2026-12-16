#pragma once

#include <stdint.h>

// Settings shared by the firmware and the host experiments.
namespace PipelineConfig {

// Sampling: one DHT22 reading every 30 seconds.
constexpr uint32_t SAMPLE_SECONDS = 30;

// Windowing: 20 samples (10 minutes), advancing by 10 samples.
constexpr uint8_t WINDOW_SAMPLES = 20;
constexpr uint8_t HOP_SAMPLES = 10;

// Plausibility limits from the DHT22 datasheet.
constexpr float MIN_TEMPERATURE_C = -40.0f;
constexpr float MAX_TEMPERATURE_C = 80.0f;
constexpr float MIN_HUMIDITY_PCT = 0.0f;
constexpr float MAX_HUMIDITY_PCT = 100.0f;

// Largest physically plausible change between two samples.
constexpr float MAX_STEP_C = 2.0f;
constexpr float MAX_STEP_PCT = 10.0f;

// After this many rejected samples in a row, the next reading
// is accepted as a new reference instead of being compared
// with a value that is now out of date.
constexpr uint8_t MAX_HELD_SAMPLES = 6;

}  // namespace PipelineConfig
