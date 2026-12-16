#include "sim_controls.h"

#include <Arduino.h>

#include "config.h"

namespace {
bool held(uint8_t pin) { return digitalRead(pin) == HIGH; }
}  // namespace

void SimControls::begin() {
  const uint8_t pins[] = {
      Config::PIN_VENT_STUCK, Config::PIN_HEATER_FAILED,
      Config::PIN_IRRIGATION_MISSED, Config::PIN_SENSOR_STUCK,
      Config::PIN_SENSOR_DEAD};
  for (uint8_t pin : pins) pinMode(pin, INPUT_PULLDOWN);
}

void SimControls::apply(GreenhouseSim &greenhouse) {
  greenhouse.setVentStuckClosed(held(Config::PIN_VENT_STUCK));
  greenhouse.setHeaterFailed(held(Config::PIN_HEATER_FAILED));
  greenhouse.setIrrigationFailed(
      held(Config::PIN_IRRIGATION_MISSED));
  const SensorFault fault =
      held(Config::PIN_SENSOR_DEAD)    ? SensorFault::Dead
      : held(Config::PIN_SENSOR_STUCK) ? SensorFault::Stuck
                                       : SensorFault::None;
  // Change the sensor fault only on transitions so the frozen
  // value holds.
  if (fault != sensorFault_) {
    greenhouse.setSensorFault(fault);
    sensorFault_ = fault;
  }
}
