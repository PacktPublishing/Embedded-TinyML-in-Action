#include <cassert>
#include <cmath>
#include <iostream>

#include "../firmware/baseline_tracker.h"
#include "../firmware/monitor_config.h"

int main() {
  // Commissioning averages the first windows.
  BaselineTracker gated(OffsetTracking::Gated);
  gated.commissioningWindow(-0.2f);
  gated.commissioningWindow(-0.4f);
  assert(!gated.commissioned());
  gated.commissioningWindow(-0.3f);
  assert(gated.commissioned());
  assert(std::fabs(gated.offsetC() + 0.3f) < 1e-5f);

  // Gated tracking follows small changes on normal windows only.
  gated.update(-0.2f, true);
  assert(gated.offsetC() > -0.3f);
  const float before = gated.offsetC();
  gated.update(-0.2f, false);                 // not judged normal
  assert(gated.offsetC() == before);
  gated.update(1.5f, true);                   // too large to be routine
  assert(gated.offsetC() == before);

  // Fixed never moves; ungated follows everything.
  BaselineTracker fixed(OffsetTracking::Fixed), ungated(OffsetTracking::Ungated);
  for (int i = 0; i < MonitorConfig::COMMISSIONING_WINDOWS; ++i) {
    fixed.commissioningWindow(0.0f);
    ungated.commissioningWindow(0.0f);
  }
  fixed.update(1.0f, true);
  ungated.update(1.0f, false);
  assert(fixed.offsetC() == 0.0f);
  assert(ungated.offsetC() > 0.0f);

  std::cout << "PASS: commissioning baseline and gated offset tracking\n";
  return 0;
}
