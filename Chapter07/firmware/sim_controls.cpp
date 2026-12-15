#include "sim_controls.h"

#include <Arduino.h>

#include "config.h"

namespace {
bool held(uint8_t pin) { return digitalRead(pin) == HIGH; }
}

void SimControls::begin() {
  const uint8_t pins[] = {Config::PIN_COOLING_FAILURE, Config::PIN_DOOR_OPEN,
                          Config::PIN_PROBE_STUCK,     Config::PIN_PROBE_SPIKES,
                          Config::PIN_PROBE_DRIFT,     Config::PIN_PROBE_DISCONNECT};
  for (uint8_t pin : pins) pinMode(pin, INPUT_PULLDOWN);
}

void SimControls::apply(ColdRoomSim &room) {
  room.setCoolingFailure(held(Config::PIN_COOLING_FAILURE));
  room.setDoorHeldOpen(held(Config::PIN_DOOR_OPEN));

  ProbeFault fault = ProbeFault::None;
  if (held(Config::PIN_PROBE_DISCONNECT)) {
    fault = ProbeFault::Disconnected;
  } else if (held(Config::PIN_PROBE_STUCK)) {
    fault = ProbeFault::Stuck;
  } else if (held(Config::PIN_PROBE_SPIKES)) {
    fault = ProbeFault::Spikes;
  } else if (held(Config::PIN_PROBE_DRIFT)) {
    fault = ProbeFault::Drift;
  }

  // Only change the fault on transitions so stuck values and drift persist.
  if (fault != activeFault_) {
    room.setProbeFault(Config::FAULTY_PROBE, fault, Config::DEMO_DRIFT_RATE_C);
    activeFault_ = fault;
  }
}
