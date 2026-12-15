// Chapter 7: Detecting sensor faults and environmental anomalies.
//
// A refrigerated storage monitor with two temperature probes. Immediate probe
// rules catch unambiguous faults, an INT8 TinyML classifier separates normal
// operation, sensor faults, and environmental anomalies over five-minute
// windows, and a decision layer confirms model-only conclusions before acting.

#include <Arduino.h>

#include "baseline_tracker.h"
#include "cold_room_sim.h"
#include "config.h"
#include "detection_decision.h"
#include "fault_classifier.h"
#include "monitor_config.h"
#include "probe_rules.h"
#include "sim_controls.h"
#include "window_features.h"

constexpr uint8_t SETTLING_WINDOWS = 2;

ColdRoomSim room(Config::SIMULATION_SEED, Config::AMBIENT_C);
SimControls controls;
ProbeRules probeRules[2];
WindowFeatures window;
RuleEvidence windowRules;
BaselineTracker baseline(OffsetTracking::Gated);
FaultClassifier classifier;
DetectionDecision decisionEngine;

uint32_t lastSampleMs = 0;
uint32_t windowsCompleted = 0;
uint32_t monitoringWindow = 0;
bool classifierReady = false;

void collectSample() {
  controls.apply(room);
  const ProbeSample sample = room.step();

  const ProbeRuleState a = probeRules[0].update(sample.a);
  const ProbeRuleState b = probeRules[1].update(sample.b);

  // Rule evidence is kept for the whole window, even if it clears.
  windowRules.faultA = windowRules.faultA || a.disconnected || a.spike || a.stuck;
  windowRules.faultB = windowRules.faultB || b.disconnected || b.spike || b.stuck;

  window.add(sample.a, a.valid, sample.b, b.valid);
}

const char *responseText(const MonitorDecision &d) {
  if (d.raiseAlert) return "ALERT: environmental anomaly";
  if (d.requestMaintenance) {
    return d.distrustedProbe == 0 ? "maintenance request for probe A"
                                  : "maintenance request for probe B";
  }
  if (d.logEvent) return "log event";
  return "none";
}

void reportWindow(const WindowFeatureVector &f, const ClassifierOutput &c,
                  const MonitorDecision &d) {
  Serial.printf("\n--- Monitoring Window %lu ---\n",
                static_cast<unsigned long>(monitoringWindow));
  Serial.printf("Cold-room temperature: %.2f C\n",
                f.values[6] + MonitorConfig::SETPOINT_C);
  Serial.printf("Features: invalid=%.3f disagreement=%.2f spread=%.2f "
                "slope=%.2f step=%.2f activity=%.2f level=%.2f\n",
                f.values[0], f.values[1], f.values[2], f.values[3],
                f.values[4], f.values[5], f.values[6]);
  Serial.printf("Rule evidence:         %s\n",
                windowRules.faultA ? "PROBE A"
                                   : (windowRules.faultB ? "PROBE B" : "NONE"));
  Serial.printf("Classifier:            %s (%.2f)\n",
                conditionName(c.result.condition), c.result.confidence);
  Serial.printf("Inference time:        %lu us\n",
                static_cast<unsigned long>(c.inferenceUs));
  Serial.printf("Monitor state:         %s\n", monitorStateName(d.state));
  Serial.printf("Response:              %s\n", responseText(d));
}

void finishWindow() {
  ++windowsCompleted;
  const WindowFeatureVector raw = window.compute(0.0f);

  if (windowsCompleted <= SETTLING_WINDOWS) {
    // Let the simulated room and probe history settle.
  } else if (!baseline.commissioned()) {
    baseline.commissioningWindow(raw.rawMeanDifferenceC);
    if (baseline.commissioned()) {
      Serial.printf("Commissioning complete. Probe offset: %.2f C\n",
                    baseline.offsetC());
    }
  } else {
    ++monitoringWindow;
    const WindowFeatureVector features = window.compute(baseline.offsetC());

    ClassifierOutput output;
    if (classifierReady) output = classifier.run(features);

    const MonitorDecision decision =
        decisionEngine.evaluate(windowRules, output.result);

    // Only windows the pipeline judges normal may adjust the offset baseline.
    baseline.update(features.rawMeanDifferenceC,
                    decision.state == MonitorState::Normal);

    reportWindow(features, output, decision);
  }

  window.reset();
  windowRules = RuleEvidence{};
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);

  controls.begin();
  classifierReady = classifier.begin();

  Serial.println("Chapter 7 cold-room monitor ready.");
  Serial.printf("TinyML classifier: %s\n", classifierReady ? "ready" : "unavailable");
  Serial.println("Observation window: 30 samples (5 cold-room minutes)");
  Serial.println("Commissioning probe offset...");
}

void loop() {
  const uint32_t nowMs = millis();
  if (static_cast<uint32_t>(nowMs - lastSampleMs) < Config::SAMPLE_PERIOD_MS) {
    return;
  }
  lastSampleMs = nowMs;

  collectSample();
  if (window.complete()) finishWindow();
}
