#pragma once

#include <Arduino.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// Each 200 ms sample advances the simulated greenhouse by 30
// seconds, so one 10-minute window (20 samples) fills in four
// real seconds and a new window follows every two seconds.
constexpr uint32_t SAMPLE_PERIOD_MS = 200;

// Simulation controls, active while held.
constexpr uint8_t PIN_FAILED_READS = 27;
constexpr uint8_t PIN_SPIKES = 26;
constexpr uint8_t PIN_STUCK_SENSOR = 25;

constexpr uint32_t SIMULATION_SEED = 2026;
constexpr float START_HOUR = 11.0f;

// Data quality is reported as degraded when this share of a
// window was filled by holding the last valid reading.
constexpr float DEGRADED_HELD_FRACTION = 0.2f;

// Samples used by the start-up benchmark.
constexpr uint32_t BENCHMARK_SAMPLES = 2880;  // one day
}  // namespace Config
