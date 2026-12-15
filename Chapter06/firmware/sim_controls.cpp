#include "sim_controls.h"

#include <Arduino.h>

#include "config.h"

void SimControls::begin() {
  const uint8_t pins[] = {Config::PIN_IMBALANCE, Config::PIN_MISALIGNMENT,
                          Config::PIN_LOOSENESS, Config::PIN_BEARING_WEAR};
  for (uint8_t pin : pins) pinMode(pin, INPUT_PULLDOWN);
}

void SimControls::apply(MotorVibrationSim &motor) {
  MotorFault fault = MotorFault::None;
  if (digitalRead(Config::PIN_IMBALANCE) == HIGH) {
    fault = MotorFault::Imbalance;
  } else if (digitalRead(Config::PIN_MISALIGNMENT) == HIGH) {
    fault = MotorFault::Misalignment;
  } else if (digitalRead(Config::PIN_LOOSENESS) == HIGH) {
    fault = MotorFault::Looseness;
  } else if (digitalRead(Config::PIN_BEARING_WEAR) == HIGH) {
    fault = MotorFault::BearingWear;
  }
  if (fault != active_) {
    motor.setFault(fault, Config::DEMO_FAULT_SEVERITY);
    active_ = fault;
  }
}
