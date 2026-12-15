#pragma once

#include <stdint.h>

#include "sim_random.h"

enum class MotorFault : uint8_t {
  None,
  Imbalance,
  Misalignment,
  Looseness,
  BearingWear,
};

const char *motorFaultName(MotorFault fault);

struct VibrationSample {
  float x = 0.0f;  // radial horizontal, g
  float y = 0.0f;  // radial vertical, g
  float z = 0.0f;  // axial, g
};

// Simulated three-axis vibration from an induction motor driving a pump.
//
// Each instance represents one machine with its own mounting and baseline
// vibration levels. Load and shaft speed wander from window to window,
// neighbouring equipment occasionally produces a mechanical knock, and four
// common mechanical faults can be injected with a severity between 0 and 1.
class MotorVibrationSim {
 public:
  explicit MotorVibrationSim(uint32_t seed);

  void setFault(MotorFault fault, float severity);
  MotorFault fault() const { return fault_; }

  // Advances the operating point. Call once before each window.
  void beginWindow();

  // Produces the next accelerometer sample.
  VibrationSample step();

  // Shaft speed reported by the motor drive, in hertz (revolutions/second).
  float reportedSpeedHz() const { return reportedSpeedHz_; }
  float load() const { return load_; }

 private:
  struct Ring {
    float envelope = 0.0f;
    float phase = 0.0f;
  };

  float ringSample(Ring &ring, float frequencyHz, float decayPerSample);

  SimRandom rng_;
  MotorFault fault_ = MotorFault::None;
  float severity_ = 0.0f;

  // Machine-specific baseline (fixed for the life of the instance).
  float radial1x_;
  float radial2x_;
  float axial1x_;
  float axial2x_;
  float harmonic3x_;
  float noise_;
  float gain_[3];
  float phase_[6];

  // Operating point (changes every window).
  float load_ = 0.8f;
  float speedHz_ = 24.5f;
  float reportedSpeedHz_ = 24.5f;
  int32_t knockAtSample_ = -1;
  int32_t sampleInWindow_ = 0;

  // Oscillator and ringing states.
  float shaftPhase_ = 0.0f;
  float bearingPhase_ = 0.0f;
  Ring bearingRing_;
  Ring knockRing_;
};
