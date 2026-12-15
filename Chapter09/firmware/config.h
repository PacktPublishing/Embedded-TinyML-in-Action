#pragma once

#include <Arduino.h>

#ifndef USE_ALL_OPS_RESOLVER
#define USE_ALL_OPS_RESOLVER 0
#endif
#ifndef DEPLOY_SECOND_MODEL
#define DEPLOY_SECOND_MODEL 1
#endif
#ifndef RUN_FAULT_CATALOGUE
#define RUN_FAULT_CATALOGUE 1
#endif
// Searching for the smallest arena tries arenas just below the
// minimum. In the pinned TensorFlow Lite Micro release, an
// arena that is only slightly too small can crash the ESP32
// instead of failing cleanly, so the search runs only in the
// desktop build.
#ifndef RUN_ARENA_SWEEP
#define RUN_ARENA_SWEEP 0
#endif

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

constexpr uint32_t SIMULATION_SEED = 2034;
constexpr float START_HOUR = 12.0f;
constexpr uint8_t CONFIRMATION_WINDOWS = 2;

// Range threshold from Chapter 5: the normal range of the
// window means in the training data.
constexpr float T_MEAN_MIN = 16.0049992f;
constexpr float T_MEAN_MAX = 26.0300007f;
constexpr float RH_MEAN_MIN = 40.5900002f;
constexpr float RH_MEAN_MAX = 86.3600006f;

// Tensor arenas for the ESP32, sized from the arena sweep with
// headroom. A 64-bit desktop needs larger arenas, so the
// desktop build overrides these values.
#ifndef MODEL_ARENA_BYTES
#define MODEL_ARENA_BYTES 2048
#endif
constexpr size_t GREENHOUSE_ARENA_BYTES = MODEL_ARENA_BYTES;
constexpr size_t BEHAVIOUR_ARENA_BYTES = MODEL_ARENA_BYTES;
// Scratch arena for the start-up sweep and the fault catalogue.
constexpr size_t SCRATCH_ARENA_BYTES = 8192;

constexpr int TIMING_RUNS = 500;
constexpr int ALLOCATION_RUNS = 20;

// An arena far too small to hold the model, which fails
// cleanly.
constexpr size_t TOO_SMALL_ARENA_BYTES = 512;
}  // namespace Config
