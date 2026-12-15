#pragma once

#include <stddef.h>
#include <stdint.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// The real node captures one window per minute. In the simulation a new
// window starts every second so the demonstration moves quickly.
constexpr uint32_t WINDOW_PERIOD_MS = 1000;

// Simulation controls. A fault is present while its button is held.
constexpr uint8_t PIN_IMBALANCE = 27;
constexpr uint8_t PIN_MISALIGNMENT = 26;
constexpr uint8_t PIN_LOOSENESS = 25;
constexpr uint8_t PIN_BEARING_WEAR = 33;

constexpr float DEMO_FAULT_SEVERITY = 0.8f;
constexpr uint32_t SIMULATION_SEED = 2026;

// Tensor arenas. The benchmark arena is reused for each model variant.
constexpr size_t DEPLOYED_ARENA_BYTES = 4096;
constexpr size_t BENCHMARK_ARENA_BYTES = 8192;
constexpr int BENCHMARK_RUNS = 200;
}  // namespace Config
