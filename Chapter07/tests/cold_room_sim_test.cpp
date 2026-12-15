#include <cassert>
#include <cmath>
#include <iostream>

#include "../firmware/cold_room_sim.h"

int main() {
  // The same seed produces the same sequence.
  ColdRoomSim a(1234), b(1234);
  for (int i = 0; i < 500; ++i) {
    const ProbeSample sa = a.step(), sb = b.step();
    assert(sa.a == sb.a && sa.b == sb.b);
  }

  // Normal operation stays near the 3-5 C control band.
  ColdRoomSim room(99);
  room.setAutomaticEvents(false);
  float lo = 100.0f, hi = -100.0f;
  for (int i = 0; i < 600; ++i) {
    const float t = room.step().a;
    lo = std::fmin(lo, t);
    hi = std::fmax(hi, t);
  }
  assert(lo > 2.0f && hi < 6.5f);

  // A cooling failure raises the temperature well above the band.
  room.setCoolingFailure(true);
  for (int i = 0; i < 120; ++i) room.step();
  assert(room.airTemperatureC() > 10.0f);

  // Probe faults change only the faulty probe.
  ColdRoomSim faulty(7);
  for (int i = 0; i < 50; ++i) faulty.step();
  faulty.setProbeFault(1, ProbeFault::Disconnected);
  const ProbeSample s = faulty.step();
  assert(s.b == -127.0f && s.a > -30.0f);

  std::cout << "PASS: cold-room simulation determinism, control band, and fault injection\n";
  return 0;
}
