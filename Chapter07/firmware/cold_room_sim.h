#pragma once

#include <stdint.h>

#include "sim_random.h"

// Faults that can be injected into one temperature probe.
enum class ProbeFault : uint8_t {
  None = 0,
  Stuck,          // reading freezes at its last value
  Spikes,         // occasional large single-sample errors
  Drift,          // slowly growing offset
  Disconnected,   // probe returns the -127 C sentinel
  Noisy,          // loose connection, heavy measurement noise
  PowerOnReset,   // intermittent 85 C power-on value
};

struct ProbeSample {
  float a = 0.0f;
  float b = 0.0f;
};

// Time-compressed thermal model of a refrigerated storage unit with two
// probes. Each call to step() advances the room by one sample period
// (10 seconds of cold-room time). The same code drives the Wokwi
// demonstration and the host-side dataset generator.
class ColdRoomSim {
 public:
  explicit ColdRoomSim(uint32_t seed, float ambientC = 25.0f);

  // Normal events: brief door openings and periodic defrost cycles.
  void setAutomaticEvents(bool enabled) { autoEvents_ = enabled; }
  void startDoorOpening(uint16_t samples) { doorSamples_ = samples; }
  void startDefrost(uint16_t samples) { defrostSamples_ = samples; }

  // Environmental anomalies.
  void setCoolingFailure(bool failed) { coolingFailure_ = failed; }
  void setDoorHeldOpen(bool open) { doorHeld_ = open; }

  // Slow, legitimate change in probe B's mounting offset (for example ice
  // build-up). Used to study concept drift; zero by default.
  void setOffsetCreep(float perSampleC) { offsetCreep_ = perSampleC; }

  // Sensor faults. probe 0 = A, probe 1 = B.
  void setProbeFault(uint8_t probe, ProbeFault fault, float driftRateC = 0.02f);

  ProbeSample step();

  float airTemperatureC() const { return air_; }
  bool compressorOn() const { return compressorOn_; }
  bool defrostActive() const { return defrostSamples_ > 0; }
  bool doorOpen() const { return doorHeld_ || doorSamples_ > 0; }
  float probeBOffsetC() const { return offsetB_; }

 private:
  struct ProbeState {
    ProbeFault fault = ProbeFault::None;
    float driftRate = 0.0f;
    float driftAccum = 0.0f;
    float stuckValue = 0.0f;
    float lastValue = 0.0f;
  };

  float applyFault(ProbeState &probe, float clean);
  static float quantise(float valueC);

  SimRandom rng_;
  float ambient_;
  float air_ = 4.0f;
  float laggedAir_ = 4.0f;
  float offsetB_ = 0.0f;
  float offsetCreep_ = 0.0f;
  bool compressorOn_ = false;
  bool coolingFailure_ = false;
  bool doorHeld_ = false;
  bool autoEvents_ = true;
  uint16_t doorSamples_ = 0;
  uint16_t defrostSamples_ = 0;
  uint16_t samplesToDefrost_ = 0;
  ProbeState probes_[2];
};
