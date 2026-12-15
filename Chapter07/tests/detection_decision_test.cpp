#include <cassert>
#include <iostream>

#include "../firmware/detection_decision.h"

int main() {
  DetectionDecision d;
  ClassifierResult normal{true, Condition::Normal, 0.95f};
  ClassifierResult anomaly{true, Condition::EnvironmentalAnomaly, 0.90f};
  ClassifierResult fault{true, Condition::SensorFault, 0.90f};
  ClassifierResult unsure{true, Condition::EnvironmentalAnomaly, 0.45f};
  RuleEvidence none;
  RuleEvidence ruleB;
  ruleB.faultB = true;

  assert(d.evaluate(none, normal).state == MonitorState::Normal);

  // An environmental anomaly needs two consecutive windows.
  MonitorDecision r = d.evaluate(none, anomaly);
  assert(r.state == MonitorState::AnomalySuspected && !r.raiseAlert && r.logEvent);
  r = d.evaluate(none, anomaly);
  assert(r.state == MonitorState::AnomalyConfirmed && r.raiseAlert);

  // A normal window resets persistence.
  d.evaluate(none, normal);
  assert(d.evaluate(none, anomaly).state == MonitorState::AnomalySuspected);

  // Low confidence is logged as uncertain and breaks persistence.
  r = d.evaluate(none, unsure);
  assert(r.state == MonitorState::Uncertain && r.logEvent && !r.raiseAlert);
  assert(d.evaluate(none, anomaly).state == MonitorState::AnomalySuspected);

  // Model-only sensor faults also need confirmation.
  assert(d.evaluate(none, fault).state == MonitorState::SensorFaultSuspected);
  r = d.evaluate(none, fault);
  assert(r.state == MonitorState::SensorFaultConfirmed && r.requestMaintenance);

  // Rule evidence is confirmed at once and names the probe.
  d.reset();
  r = d.evaluate(ruleB, normal);
  assert(r.state == MonitorState::SensorFaultConfirmed && r.fromRules && r.distrustedProbe == 1);

  std::cout << "PASS: rule-first decisions with persistence confirmation\n";
  return 0;
}
