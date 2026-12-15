#include <cassert>
#include <iostream>

#include "../firmware/probe_rules.h"

int main() {
  ProbeRules rules;

  // Plausible, changing readings raise nothing.
  for (int i = 0; i < 10; ++i) {
    const ProbeRuleState s = rules.update(4.0f + 0.125f * i);
    assert(s.valid && !s.spike && !s.stuck && !s.disconnected);
  }

  // A jump larger than 2 C is a spike.
  assert(rules.update(9.0f).spike);
  assert(!rules.update(9.125f).spike);

  // Three consecutive -127 C readings mean the probe is disconnected.
  rules.update(-127.0f);
  rules.update(-127.0f);
  assert(!rules.state().disconnected);
  assert(rules.update(-127.0f).disconnected);
  assert(!rules.update(5.0f).disconnected);

  // The 85 C power-on value is never treated as a valid reading.
  assert(!rules.update(85.0f).valid);

  // Twenty identical consecutive readings mean the probe is stuck.
  rules.reset();
  ProbeRuleState s;
  for (int i = 0; i <= 20; ++i) s = rules.update(3.5f);
  assert(s.stuck);

  std::cout << "PASS: probe rules for spikes, disconnection, and stuck readings\n";
  return 0;
}
