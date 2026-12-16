#pragma once

#include <Arduino.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// Each 100 ms sample advances the simulated greenhouse by 30
// seconds, as in Chapter 5. Reporting uses simulated time, so
// the duty cycle and the intervals are in greenhouse time.
constexpr uint32_t SAMPLE_PERIOD_MS = 100;
constexpr uint32_t SIM_MS_PER_SAMPLE = 30000;

// Simulation controls, active while held.
constexpr uint8_t PIN_VENT_STUCK = 27;
constexpr uint8_t PIN_HEATER_FAILED = 26;
constexpr uint8_t PIN_IRRIGATION_MISSED = 25;
constexpr uint8_t PIN_SENSOR_STUCK = 33;
// Held to make the gateway unreachable: no acknowledgements.
constexpr uint8_t PIN_LINK_DOWN = 32;
// Pressed to have the simulated server send a command: a
// heartbeat every hour instead of every 6 hours.
constexpr uint8_t PIN_SERVER_COMMAND = 14;

constexpr uint32_t SIMULATION_SEED = 2034;
constexpr float START_HOUR = 12.0f;
constexpr uint8_t CONFIRMATION_WINDOWS = 2;

// Tensor arena for the greenhouse model. A 64-bit desktop needs
// a larger one (see Chapter 9), so the desktop build overrides
// it.
#ifndef ARENA_BYTES_OVERRIDE
#define ARENA_BYTES_OVERRIDE 2048
#endif
constexpr size_t ARENA_BYTES = ARENA_BYTES_OVERRIDE;

// LoRaWAN spreading factor for the uplinks (7 to 12).
constexpr uint8_t SPREADING_FACTOR = 9;
}  // namespace Config
