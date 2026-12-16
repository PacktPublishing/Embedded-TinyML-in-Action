#pragma once

#include <Arduino.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// Each 100 ms sample advances the simulated greenhouse by 30
// seconds, as in Chapters 5 and 11.
constexpr uint32_t SAMPLE_PERIOD_MS = 100;
constexpr uint32_t SIM_MS_PER_SAMPLE = 30000;

// Simulation controls, active while held.
constexpr uint8_t PIN_VENT_STUCK = 27;
constexpr uint8_t PIN_HEATER_FAILED = 26;
constexpr uint8_t PIN_IRRIGATION_MISSED = 25;
constexpr uint8_t PIN_SENSOR_STUCK = 33;
// Slide switches: the sensor stops answering; the next update
// is damaged on the way.
constexpr uint8_t PIN_SENSOR_DEAD = 32;
constexpr uint8_t PIN_CORRUPT_UPDATE = 19;
// Pushbuttons: the simulated server sends new settings, or a
// new model.
constexpr uint8_t PIN_SEND_SETTINGS = 21;
constexpr uint8_t PIN_SEND_UPDATE = 18;

constexpr uint32_t SIMULATION_SEED = 2035;
constexpr float START_HOUR = 6.0f;
// Midsummer, day 200: far from the late-April season the
// factory model was trained in.
constexpr float SEASON_DAY = 200.0f;

#ifndef ARENA_BYTES_OVERRIDE
#define ARENA_BYTES_OVERRIDE 2048
#endif
constexpr size_t ARENA_BYTES = ARENA_BYTES_OVERRIDE;

constexpr uint8_t SPREADING_FACTOR = 9;
}  // namespace Config
