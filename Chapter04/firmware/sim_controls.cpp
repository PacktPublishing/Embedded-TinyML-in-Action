#include "sim_controls.h"

#include <Arduino.h>

#include "config.h"

namespace {
bool held(uint8_t pin) {
  return digitalRead(pin) == HIGH;
}
}  // namespace

void SimControls::begin() {
  const uint8_t pins[] = {Config::PIN_FAILED_READS,
                          Config::PIN_SPIKES,
                          Config::PIN_STUCK_SENSOR};
  for (uint8_t pin : pins) pinMode(pin, INPUT_PULLDOWN);
}

void SimControls::apply(GreenhouseSim &greenhouse) {
  SensorFault fault = SensorFault::None;
  if (held(Config::PIN_FAILED_READS)) {
    fault = SensorFault::Dropouts;
  } else if (held(Config::PIN_SPIKES)) {
    fault = SensorFault::Spikes;
  } else if (held(Config::PIN_STUCK_SENSOR)) {
    fault = SensorFault::Stuck;
  }
  // Change the fault only on transitions so a stuck value
  // holds.
  if (fault != activeFault_) {
    greenhouse.setSensorFault(fault);
    activeFault_ = fault;
  }
}
