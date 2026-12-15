#include "cold_room_sim.h"

#include <math.h>

namespace {

constexpr float AMBIENT_GAIN = 0.005f;     // heat leak per sample
constexpr float COOLING_PER_SAMPLE = 0.30f;
constexpr float DOOR_GAIN_PER_SAMPLE = 0.35f;
constexpr float DEFROST_HEAT_PER_SAMPLE = 0.15f;
constexpr float COMPRESSOR_ON_C = 5.0f;
constexpr float COMPRESSOR_OFF_C = 3.0f;
constexpr float PROBE_B_LAG = 0.4f;
constexpr float PROBE_NOISE_C = 0.04f;
constexpr uint16_t DEFROST_PERIOD_SAMPLES = 360;   // one cold-room hour
constexpr uint16_t DEFROST_DURATION_SAMPLES = 12;
constexpr float DOOR_OPEN_PROBABILITY = 0.004f;

}  // namespace

ColdRoomSim::ColdRoomSim(uint32_t seed, float ambientC)
    : rng_(seed), ambient_(ambientC) {
  air_ = rng_.uniform(3.0f, 5.0f);
  laggedAir_ = air_;
  offsetB_ = rng_.uniform(0.1f, 0.5f);
  compressorOn_ = rng_.uniform() < 0.5f;
  samplesToDefrost_ =
      static_cast<uint16_t>(rng_.uniform(60.0f, DEFROST_PERIOD_SAMPLES));
}

void ColdRoomSim::setProbeFault(uint8_t probe, ProbeFault fault,
                                float driftRateC) {
  if (probe > 1) return;
  ProbeState &state = probes_[probe];
  state.fault = fault;
  state.driftRate = driftRateC;
  state.driftAccum = 0.0f;
  state.stuckValue = state.lastValue;
}

float ColdRoomSim::quantise(float valueC) {
  // DS18B20 12-bit resolution.
  return roundf(valueC / 0.0625f) * 0.0625f;
}

float ColdRoomSim::applyFault(ProbeState &probe, float clean) {
  float value = clean;
  switch (probe.fault) {
    case ProbeFault::None:
      break;
    case ProbeFault::Stuck:
      return probe.stuckValue;
    case ProbeFault::Spikes:
      if (rng_.uniform() < 0.15f) {
        const float sign = rng_.uniform() < 0.5f ? -1.0f : 1.0f;
        value += sign * rng_.uniform(3.0f, 8.0f);
      }
      break;
    case ProbeFault::Drift:
      probe.driftAccum += probe.driftRate;
      value += probe.driftAccum;
      break;
    case ProbeFault::Disconnected:
      return -127.0f;
    case ProbeFault::Noisy:
      value += rng_.normal(0.0f, 0.7f);
      break;
    case ProbeFault::PowerOnReset:
      if (rng_.uniform() < 0.3f) return 85.0f;
      break;
  }
  return quantise(value);
}

ProbeSample ColdRoomSim::step() {
  // Normal events.
  if (autoEvents_) {
    if (doorSamples_ == 0 && !doorHeld_ &&
        rng_.uniform() < DOOR_OPEN_PROBABILITY) {
      doorSamples_ = static_cast<uint16_t>(rng_.uniform(2.0f, 6.99f));
    }
    if (samplesToDefrost_ > 0) {
      --samplesToDefrost_;
    } else {
      defrostSamples_ = DEFROST_DURATION_SAMPLES;
      samplesToDefrost_ = DEFROST_PERIOD_SAMPLES;
    }
  }

  const bool defrost = defrostSamples_ > 0;

  // Compressor hysteresis. A cooling failure or defrost
  // stops cooling.
  if (coolingFailure_ || defrost) {
    compressorOn_ = false;
  } else if (air_ > COMPRESSOR_ON_C) {
    compressorOn_ = true;
  } else if (air_ < COMPRESSOR_OFF_C) {
    compressorOn_ = false;
  }

  float delta = AMBIENT_GAIN * (ambient_ - air_);
  if (compressorOn_) delta -= COOLING_PER_SAMPLE;
  if (doorOpen()) delta += DOOR_GAIN_PER_SAMPLE;
  if (defrost) delta += DEFROST_HEAT_PER_SAMPLE;
  air_ += delta;

  if (doorSamples_ > 0) --doorSamples_;
  if (defrostSamples_ > 0) --defrostSamples_;

  offsetB_ += offsetCreep_;

  // Probe B sits further from the air stream: lagged and offset.
  laggedAir_ += (air_ - laggedAir_) * PROBE_B_LAG;

  const float cleanA = air_ + rng_.normal(0.0f, PROBE_NOISE_C);
  const float cleanB = laggedAir_ + offsetB_ + rng_.normal(0.0f, PROBE_NOISE_C);

  ProbeSample sample;
  sample.a = applyFault(probes_[0], cleanA);
  sample.b = applyFault(probes_[1], cleanB);
  probes_[0].lastValue = sample.a;
  probes_[1].lastValue = sample.b;
  return sample;
}
