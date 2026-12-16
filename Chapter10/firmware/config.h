#pragma once

#include <Arduino.h>

namespace Config {
constexpr uint32_t SERIAL_BAUD = 115200;

// Each 100 ms sample advances the simulated greenhouse by 30
// seconds, as in Chapter 5.
constexpr uint32_t SAMPLE_PERIOD_MS = 100;

// Simulation controls, active while held.
constexpr uint8_t PIN_VENT_STUCK = 27;
constexpr uint8_t PIN_HEATER_FAILED = 26;
constexpr uint8_t PIN_IRRIGATION_MISSED = 25;
constexpr uint8_t PIN_SENSOR_STUCK = 33;

// A real DHT22, read only to time the sensor transaction.
constexpr uint8_t PIN_DHT22 = 15;
constexpr uint32_t DHT22_MIN_INTERVAL_MS = 2100;
constexpr int DHT22_READS = 5;

constexpr uint32_t SIMULATION_SEED = 2034;
constexpr float START_HOUR = 12.0f;
constexpr uint8_t CONFIRMATION_WINDOWS = 2;

// Repetitions for each timed stage.
constexpr int PIPELINE_SAMPLES = 1000;
constexpr int DETECTOR_RUNS = 400;
constexpr int SERIAL_LINES = 10;
constexpr int BEGIN_RUNS = 10;

// Arenas: one for the timed models, one for the monitor. A
// 64-bit desktop needs a larger monitor arena (see Chapter 9),
// so the desktop build overrides it.
constexpr size_t ARENA_BYTES = 4096;
#ifndef MONITOR_ARENA_BYTES
#define MONITOR_ARENA_BYTES 2048
#endif
constexpr size_t MONITOR_ARENA = MONITOR_ARENA_BYTES;
}  // namespace Config
