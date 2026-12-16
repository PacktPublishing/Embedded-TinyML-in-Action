#pragma once

#include "greenhouse_sim.h"

// Reads the Wokwi pushbuttons and applies the matching fault to
// the simulated greenhouse while the button is held.
class SimControls {
 public:
  void begin();
  void apply(GreenhouseSim &greenhouse);

 private:
  SensorFault sensorFault_ = SensorFault::None;
};
