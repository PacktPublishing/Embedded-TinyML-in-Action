#pragma once

#include "motor_vibration_sim.h"

// Reads the Wokwi pushbuttons and injects the matching mechanical fault into
// the simulated motor while the button is held.
class SimControls {
 public:
  void begin();
  void apply(MotorVibrationSim &motor);

 private:
  MotorFault active_ = MotorFault::None;
};
