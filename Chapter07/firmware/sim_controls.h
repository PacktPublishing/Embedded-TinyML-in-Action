#pragma once

#include "cold_room_sim.h"

// Reads the Wokwi pushbuttons and applies the matching condition to the
// simulated cold room. A condition stays active while its button is held.
class SimControls {
 public:
  void begin();
  void apply(ColdRoomSim &room);

 private:
  ProbeFault activeFault_ = ProbeFault::None;
};
