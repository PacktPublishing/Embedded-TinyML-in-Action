#include "detection_decision.h"

#include "monitor_config.h"

void DetectionDecision::reset() {
  faultWindows_ = 0;
  anomalyWindows_ = 0;
}

MonitorDecision DetectionDecision::evaluate(const RuleEvidence &rules,
                                            const ClassifierResult &model) {
  MonitorDecision decision;

  // Clear rule violations are confirmed immediately.
  if (rules.any()) {
    faultWindows_ = 0;
    anomalyWindows_ = 0;
    decision.state = MonitorState::SensorFaultConfirmed;
    decision.fromRules = true;
    decision.logEvent = true;
    decision.requestMaintenance = true;
    decision.distrustedProbe = rules.faultA ? 0 : 1;
    return decision;
  }

  // A missing or low-confidence prediction is recorded, not acted upon.
  if (!model.valid || model.confidence < MonitorConfig::MIN_CLASS_CONFIDENCE) {
    faultWindows_ = 0;
    anomalyWindows_ = 0;
    decision.state = MonitorState::Uncertain;
    decision.logEvent = true;
    return decision;
  }

  switch (model.condition) {
    case Condition::Normal:
      faultWindows_ = 0;
      anomalyWindows_ = 0;
      decision.state = MonitorState::Normal;
      break;

    case Condition::SensorFault:
      anomalyWindows_ = 0;
      if (faultWindows_ < 255) ++faultWindows_;
      decision.logEvent = true;
      if (faultWindows_ >= MonitorConfig::CONFIRMATION_WINDOWS) {
        decision.state = MonitorState::SensorFaultConfirmed;
        decision.requestMaintenance = true;
      } else {
        decision.state = MonitorState::SensorFaultSuspected;
      }
      break;

    case Condition::EnvironmentalAnomaly:
      faultWindows_ = 0;
      if (anomalyWindows_ < 255) ++anomalyWindows_;
      decision.logEvent = true;
      if (anomalyWindows_ >= MonitorConfig::CONFIRMATION_WINDOWS) {
        decision.state = MonitorState::AnomalyConfirmed;
        decision.raiseAlert = true;
      } else {
        decision.state = MonitorState::AnomalySuspected;
      }
      break;
  }
  return decision;
}

const char *monitorStateName(MonitorState state) {
  switch (state) {
    case MonitorState::Normal: return "NORMAL";
    case MonitorState::Uncertain: return "UNCERTAIN";
    case MonitorState::SensorFaultSuspected: return "SENSOR FAULT SUSPECTED";
    case MonitorState::SensorFaultConfirmed: return "SENSOR FAULT CONFIRMED";
    case MonitorState::AnomalySuspected: return "ANOMALY SUSPECTED";
    case MonitorState::AnomalyConfirmed: return "ANOMALY CONFIRMED";
  }
  return "UNKNOWN";
}

const char *conditionName(Condition condition) {
  switch (condition) {
    case Condition::Normal: return "NORMAL";
    case Condition::SensorFault: return "SENSOR_FAULT";
    case Condition::EnvironmentalAnomaly: return "ENVIRONMENTAL_ANOMALY";
  }
  return "UNKNOWN";
}
