#pragma once

#include <Arduino.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// Each 100 ms sample advances the simulated greenhouse by 30
// seconds: one simulated hour passes every 12 real seconds.
constexpr uint32_t SAMPLE_PERIOD_MS = 100;

// Simulation controls, active while held.
constexpr uint8_t PIN_VENT_STUCK = 27;
constexpr uint8_t PIN_HEATER_FAILED = 26;
constexpr uint8_t PIN_IRRIGATION_MISSED = 25;
constexpr uint8_t PIN_SENSOR_STUCK = 33;

constexpr uint32_t SIMULATION_SEED = 2034;
constexpr float START_HOUR = 12.0f;

// Consecutive flagged windows before an alarm is confirmed.
constexpr uint8_t CONFIRMATION_WINDOWS = 2;

// Tensor arena for the INT8 autoencoder.
constexpr size_t ARENA_BYTES = 4096;
constexpr int BENCHMARK_RUNS = 200;

// Largest INT8 output difference accepted by the parity check:
// one rounding step in each of the model's four layers.
constexpr int PARITY_MAX_STEP = 4;
}  // namespace Config
