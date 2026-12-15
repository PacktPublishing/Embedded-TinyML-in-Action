#pragma once

#include <Arduino.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// Each 200 ms sample advances the simulated cold room by 10 seconds, so one
// five-minute observation window completes every six real seconds.
constexpr uint32_t SAMPLE_PERIOD_MS = 200;

// Simulation controls. Faults are injected into probe B while held.
constexpr uint8_t PIN_COOLING_FAILURE = 27;
constexpr uint8_t PIN_DOOR_OPEN = 26;
constexpr uint8_t PIN_PROBE_STUCK = 25;
constexpr uint8_t PIN_PROBE_SPIKES = 33;
constexpr uint8_t PIN_PROBE_DRIFT = 32;
constexpr uint8_t PIN_PROBE_DISCONNECT = 14;

constexpr uint8_t FAULTY_PROBE = 1;            // probe B
constexpr float DEMO_DRIFT_RATE_C = 0.03f;     // per sample
constexpr uint32_t SIMULATION_SEED = 2026;
constexpr float AMBIENT_C = 25.0f;
}
