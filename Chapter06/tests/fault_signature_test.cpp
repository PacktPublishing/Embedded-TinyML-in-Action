#include <cassert>
#include <iostream>

#include "../firmware/motor_vibration_sim.h"
#include "../firmware/vibration_features.h"

namespace {
// Mean feature vector over several windows of one machine.
FeatureVector average(MotorFault fault) {
  MotorVibrationSim sim(42);
  sim.setFault(fault, 0.8f);
  FeatureVector mean;
  const int windows = 20;
  for (int w = 0; w < windows; ++w) {
    sim.beginWindow();
    StreamingFeatures f;
    f.begin(sim.reportedSpeedHz());
    while (!f.complete()) f.add(sim.step());
    const FeatureVector v = f.compute();
    for (size_t i = 0; i < VibrationConfig::FEATURE_COUNT; ++i) mean.values[i] += v.values[i] / windows;
  }
  return mean;
}
}  // namespace

// Each injected fault moves the features an analyst would expect.
int main() {
  const FeatureVector healthy = average(MotorFault::None);
  const FeatureVector imbalance = average(MotorFault::Imbalance);
  const FeatureVector misalignment = average(MotorFault::Misalignment);
  const FeatureVector looseness = average(MotorFault::Looseness);
  const FeatureVector bearing = average(MotorFault::BearingWear);

  assert(imbalance.values[3] > healthy.values[3] + 0.5f);       // x 1x amplitude
  assert(misalignment.values[8] > healthy.values[8] + 1.0f);    // z 2x amplitude
  assert(looseness.values[15] > healthy.values[15] + 1.5f);     // y 0.5x amplitude
  assert(bearing.values[10] > healthy.values[10] + 0.3f);       // y kurtosis
  assert(bearing.values[13] > healthy.values[13] + 0.5f);       // y high-frequency RMS

  std::cout << "PASS: fault signatures for imbalance, misalignment, looseness, and bearing wear\n";
  return 0;
}
