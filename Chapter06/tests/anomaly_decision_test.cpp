#include <cassert>
#include <iostream>

#include "../firmware/anomaly_decision.h"

int main() {
  AnomalyDecision d(1.0f);
  assert(d.update(0.2f) == MonitorState::Normal);
  // One window above the threshold is only suspected.
  assert(d.update(1.5f) == MonitorState::AnomalySuspected);
  // A single quiet window clears the suspicion.
  assert(d.update(0.5f) == MonitorState::Normal);
  // Two consecutive windows confirm the anomaly, and it stays confirmed.
  assert(d.update(2.0f) == MonitorState::AnomalySuspected);
  assert(d.update(2.0f) == MonitorState::AnomalyConfirmed);
  assert(d.update(3.0f) == MonitorState::AnomalyConfirmed);
  // A score equal to the threshold counts as normal.
  assert(d.update(1.0f) == MonitorState::Normal);

  std::cout << "PASS: anomaly decisions with two-window confirmation\n";
  return 0;
}
