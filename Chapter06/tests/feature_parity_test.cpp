#include <cassert>
#include <cmath>
#include <iostream>
#include <vector>

#include "../firmware/motor_vibration_sim.h"
#include "../firmware/vibration_features.h"

// The streaming features must match a conventional buffered computation.
int main() {
  const MotorFault faults[] = {MotorFault::None, MotorFault::Imbalance,
                               MotorFault::Misalignment, MotorFault::Looseness,
                               MotorFault::BearingWear};
  float worst = 0.0f;
  for (MotorFault fault : faults) {
    MotorVibrationSim sim(99);
    sim.setFault(fault, 0.8f);
    for (int w = 0; w < 5; ++w) {
      sim.beginWindow();
      std::vector<VibrationSample> window;
      StreamingFeatures streaming;
      streaming.begin(sim.reportedSpeedHz());
      while (!streaming.complete()) {
        window.push_back(sim.step());
        streaming.add(window.back());
      }
      const FeatureVector a = streaming.compute();
      const FeatureVector b = computeBufferedFeatures(window.data(), window.size(),
                                                      sim.reportedSpeedHz());
      for (size_t i = 0; i < VibrationConfig::FEATURE_COUNT; ++i) {
        worst = std::fmax(worst, std::fabs(a.values[i] - b.values[i]));
      }
    }
  }
  assert(worst < 0.01f);
  std::cout << "PASS: streaming and buffered features agree (largest difference "
            << worst << ")\n";
  return 0;
}
