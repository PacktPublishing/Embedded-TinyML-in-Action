#include "motor_vibration_sim.h"

#include <math.h>

#include "vibration_config.h"

namespace {

constexpr float TWO_PI = 6.28318531f;
constexpr float DT = 1.0f / VibrationConfig::SAMPLE_RATE_HZ;

// Outer-race bearing defect frequency as a multiple of shaft speed, and the
// structural resonance that each defect impact excites.
constexpr float BPFO_ORDER = 3.58f;
constexpr float BEARING_RESONANCE_HZ = 520.0f;
constexpr float KNOCK_RESONANCE_HZ = 180.0f;

float wrap(float phase) { return phase >= TWO_PI ? phase - TWO_PI : phase; }

}  // namespace

const char *motorFaultName(MotorFault fault) {
  switch (fault) {
    case MotorFault::None: return "none";
    case MotorFault::Imbalance: return "imbalance";
    case MotorFault::Misalignment: return "misalignment";
    case MotorFault::Looseness: return "looseness";
    case MotorFault::BearingWear: return "bearing_wear";
  }
  return "unknown";
}

MotorVibrationSim::MotorVibrationSim(uint32_t seed) : rng_(seed) {
  // Machines of the same model and installation differ only moderately.
  radial1x_ = rng_.uniform(0.035f, 0.050f);
  radial2x_ = rng_.uniform(0.010f, 0.014f);
  axial1x_ = rng_.uniform(0.012f, 0.018f);
  axial2x_ = rng_.uniform(0.007f, 0.010f);
  harmonic3x_ = rng_.uniform(0.003f, 0.005f);
  noise_ = rng_.uniform(0.011f, 0.014f);
  for (float &g : gain_) g = rng_.uniform(0.92f, 1.08f);
  for (float &p : phase_) p = rng_.uniform(0.0f, TWO_PI);
  load_ = rng_.uniform(0.6f, 1.0f);
}

void MotorVibrationSim::setFault(MotorFault fault, float severity) {
  fault_ = fault;
  severity_ = severity < 0.0f ? 0.0f : (severity > 1.0f ? 1.0f : severity);
}

void MotorVibrationSim::beginWindow() {
  // Load wanders slowly; induction motor slip lowers speed under load.
  load_ += rng_.normal(0.0f, 0.04f);
  if (load_ < 0.5f) load_ = 0.5f;
  if (load_ > 1.0f) load_ = 1.0f;
  speedHz_ = 24.9f - 0.6f * load_ + rng_.normal(0.0f, 0.02f);
  reportedSpeedHz_ = speedHz_ * (1.0f + rng_.normal(0.0f, 0.002f));

  // About one window in thirty contains a knock from nearby equipment.
  knockAtSample_ = rng_.uniform() < 0.033f
                       ? static_cast<int32_t>(rng_.uniform(0.0f, 480.0f))
                       : -1;
  sampleInWindow_ = 0;
}

float MotorVibrationSim::ringSample(Ring &ring, float frequencyHz,
                                    float decayPerSample) {
  const float value = ring.envelope * sinf(ring.phase);
  ring.phase = wrap(ring.phase + TWO_PI * frequencyHz * DT);
  ring.envelope *= decayPerSample;
  return value;
}

VibrationSample MotorVibrationSim::step() {
  const float s = severity_;
  // Running-speed vibration grows with load. At low flow the pump also
  // recirculates, which adds broadband hydraulic turbulence.
  const float loadGain = 0.55f + 0.45f * load_;
  const float lowFlow = 1.0f - load_;
  const float turbulence = 1.0f + 1.6f * lowFlow * lowFlow;

  float r1 = radial1x_ * loadGain;
  float r2 = radial2x_ * loadGain;
  float a1 = axial1x_ * loadGain;
  float a2 = axial2x_ * loadGain;
  float r3 = harmonic3x_;
  float subharmonic = 0.0f;
  float noise = noise_ * turbulence;

  switch (fault_) {
    case MotorFault::Imbalance:
      // A heavy spot adds a once-per-revolution radial force.
      r1 *= 1.0f + 1.8f * s;
      break;
    case MotorFault::Misalignment:
      // Coupling misalignment raises axial vibration, especially at 2x.
      a1 *= 1.0f + 2.5f * s;
      a2 *= 1.0f + 6.0f * s;
      r2 *= 1.0f + 2.0f * s;
      break;
    case MotorFault::Looseness:
      // A loose foot produces a half-order component and extra harmonics.
      subharmonic = 0.030f * s;
      r3 += 0.030f * s;
      r2 *= 1.0f + 1.0f * s;
      break;
    case MotorFault::BearingWear:
      noise *= 1.0f + 0.3f * s;
      break;
    case MotorFault::None:
      break;
  }

  const float th = shaftPhase_;
  const float x = gain_[0] * (r1 * cosf(th + phase_[0]) +
                              r2 * cosf(2.0f * th + phase_[1]) +
                              r3 * cosf(3.0f * th + phase_[2]) +
                              subharmonic * cosf(0.5f * th + phase_[3]));
  const float y = gain_[1] * (r1 * sinf(th + phase_[0]) +
                              r2 * sinf(2.0f * th + phase_[1]) +
                              r3 * sinf(3.0f * th + phase_[2]) +
                              1.5f * subharmonic * sinf(0.5f * th + phase_[3]));
  const float z = gain_[2] * (a1 * cosf(th + phase_[4]) +
                              a2 * cosf(2.0f * th + phase_[5]));

  // Outer-race defect: an impact every time a ball passes the damage.
  float bearing = 0.0f;
  if (fault_ == MotorFault::BearingWear) {
    bearingPhase_ += BPFO_ORDER * speedHz_ * DT;
    if (bearingPhase_ >= 1.0f) {
      bearingPhase_ -= 1.0f;
      bearingRing_.envelope += 0.25f * s * rng_.uniform(0.7f, 1.3f);
    }
    bearing = ringSample(bearingRing_, BEARING_RESONANCE_HZ, 0.83f);
  }

  // Occasional knock from neighbouring machinery (healthy, but unusual).
  if (sampleInWindow_ == knockAtSample_) {
    knockRing_.envelope = rng_.uniform(0.15f, 0.45f);
  }
  const float knock = ringSample(knockRing_, KNOCK_RESONANCE_HZ, 0.965f);

  ++sampleInWindow_;
  shaftPhase_ = shaftPhase_ + TWO_PI * speedHz_ * DT;
  // Keep 0.5x continuous by wrapping every two revolutions.
  if (shaftPhase_ >= 2.0f * TWO_PI) shaftPhase_ -= 2.0f * TWO_PI;

  VibrationSample out;
  out.x = x + 0.6f * bearing + 0.8f * knock + rng_.normal(0.0f, noise);
  out.y = y + 1.0f * bearing + 1.0f * knock + rng_.normal(0.0f, noise);
  out.z = z + 0.3f * bearing + 0.5f * knock + rng_.normal(0.0f, noise);
  return out;
}
