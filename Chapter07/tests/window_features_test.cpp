#include <cassert>
#include <cmath>
#include <iostream>

#include "../firmware/window_features.h"

namespace {
bool near(float a, float b, float tol = 1e-3f) { return std::fabs(a - b) < tol; }
}

int main() {
  // Healthy pair: B follows A with a constant 0.3 C offset.
  WindowFeatures w;
  for (size_t i = 0; i < MonitorConfig::WINDOW_SAMPLES; ++i) {
    const float a = 4.0f + 0.1f * static_cast<float>(i);
    w.add(a, true, a + 0.3f, true);
  }
  assert(w.complete());
  WindowFeatureVector f = w.compute(-0.3f);
  assert(near(f.values[0], 0.0f));            // no invalid readings
  assert(near(f.values[1], 0.0f));            // offset fully explained
  assert(near(f.values[3], 3.0f, 0.01f));     // 0.1 C/sample over 30 samples
  assert(near(f.values[5], 1.0f));            // both probes equally active
  assert(near(f.rawMeanDifferenceC, -0.3f));

  // Stuck B and one invalid A reading.
  w.reset();
  for (size_t i = 0; i < MonitorConfig::WINDOW_SAMPLES; ++i) {
    const float a = 4.0f + 0.1f * static_cast<float>(i);
    w.add(i == 5 ? -127.0f : a, i != 5, 3.5f, true);
  }
  f = w.compute(0.0f);
  assert(near(f.values[0], 1.0f / 60.0f));
  assert(near(f.values[5], 0.0f));            // stuck probe has no activity
  assert(f.values[4] > 0.1f);                 // step across the invalid gap

  std::cout << "PASS: window features for healthy, stuck, and invalid probe data\n";
  return 0;
}
