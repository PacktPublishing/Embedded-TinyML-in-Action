#pragma once

#include <stdint.h>

enum class Condition : uint8_t {
  Normal = 0,
  SensorFault = 1,
  EnvironmentalAnomaly = 2,
};

enum class MonitorState : uint8_t {
  Normal = 0,
  Uncertain,
  SensorFaultSuspected,
  SensorFaultConfirmed,
  AnomalySuspected,
  AnomalyConfirmed,
};

// Window-level evidence from the immediate probe rules.
struct RuleEvidence {
  bool faultA = false;
  bool faultB = false;
  bool any() const { return faultA || faultB; }
};

struct ClassifierResult {
  bool valid = false;
  Condition condition = Condition::Normal;
  float confidence = 0.0f;
};

struct MonitorDecision {
  MonitorState state = MonitorState::Normal;
  bool fromRules = false;
  bool logEvent = false;
  bool requestMaintenance = false;
  bool raiseAlert = false;
  int8_t distrustedProbe = -1;   // -1 none, 0 = A, 1 = B
};

// Combines immediate rule evidence with the classifier output and applies
// persistence: model-only conclusions must repeat over consecutive windows
// before they become confirmed.
class DetectionDecision {
 public:
  void reset();
  MonitorDecision evaluate(const RuleEvidence &rules,
                           const ClassifierResult &model);

 private:
  uint8_t faultWindows_ = 0;
  uint8_t anomalyWindows_ = 0;
};

const char *monitorStateName(MonitorState state);
const char *conditionName(Condition condition);
