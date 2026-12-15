#pragma once

#include "greenhouse_sim.h"

// Reads the Wokwi pushbuttons and applies the matching
// sensor fault to the simulated greenhouse while it is held.
class SimControls {
 public:
  void begin();
  void apply(GreenhouseSim &greenhouse);

 private:
  SensorFault activeFault_ = SensorFault::None;
};
