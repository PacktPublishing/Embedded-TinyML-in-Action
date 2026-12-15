#include <cassert>
#include <cmath>
#include <iostream>

#include "../firmware/motor_vibration_sim.h"

int main() {
  // The same seed always produces the same vibration.
  MotorVibrationSim a(11), b(11);
  for (int w = 0; w < 3; ++w) {
    a.beginWindow();
    b.beginWindow();
    for (int i = 0; i < 512; ++i) {
      const VibrationSample sa = a.step(), sb = b.step();
      assert(sa.x == sb.x && sa.y == sb.y && sa.z == sb.z);
    }
  }

  // Load stays in its operating range and speed follows motor slip.
  MotorVibrationSim m(5);
  for (int w = 0; w < 2000; ++w) {
    m.beginWindow();
    assert(m.load() >= 0.5f && m.load() <= 1.0f);
    assert(m.reportedSpeedHz() > 24.0f && m.reportedSpeedHz() < 24.8f);
  }

  // Healthy vibration has a plausible level (tens of milli-g RMS).
  MotorVibrationSim h(3);
  h.beginWindow();
  double sum = 0.0;
  for (int i = 0; i < 512; ++i) {
    const VibrationSample s = h.step();
    sum += s.y * s.y;
  }
  const double rms = std::sqrt(sum / 512.0);
  assert(rms > 0.01 && rms < 0.1);

  std::cout << "PASS: motor vibration simulation determinism, operating range, and level\n";
  return 0;
}
