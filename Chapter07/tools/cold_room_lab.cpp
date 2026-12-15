// Host-side laboratory for Chapter 7.
//
//   cold_room_lab dataset  <out.csv> <episodes> <seed>
//   cold_room_lab evaluate <float_model.txt> <results.json> <seed>
//
// Both commands drive the same C++ simulator, rules, feature builder,
// baseline tracker, and decision logic that run on the ESP32.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "../firmware/baseline_tracker.h"
#include "../firmware/cold_room_sim.h"
#include "../firmware/detection_decision.h"
#include "../firmware/monitor_config.h"
#include "../firmware/probe_rules.h"
#include "../firmware/window_features.h"
#include "float_mlp.h"

namespace {

enum class Scenario {
  Normal,
  CoolingFailure,
  DoorLeftOpen,
  Stuck,
  Spikes,
  Drift,
  Disconnected,
  Noisy,
  PowerOnReset,
};

const char *scenarioName(Scenario s) {
  switch (s) {
    case Scenario::Normal: return "normal";
    case Scenario::CoolingFailure: return "cooling_failure";
    case Scenario::DoorLeftOpen: return "door_left_open";
    case Scenario::Stuck: return "stuck_probe";
    case Scenario::Spikes: return "spiking_probe";
    case Scenario::Drift: return "drifting_probe";
    case Scenario::Disconnected: return "disconnected_probe";
    case Scenario::Noisy: return "noisy_probe";
    case Scenario::PowerOnReset: return "power_on_reset";
  }
  return "?";
}

int labelOf(Scenario s) {
  switch (s) {
    case Scenario::Normal: return 0;
    case Scenario::CoolingFailure:
    case Scenario::DoorLeftOpen: return 2;
    default: return 1;
  }
}

ProbeFault faultOf(Scenario s) {
  switch (s) {
    case Scenario::Stuck: return ProbeFault::Stuck;
    case Scenario::Spikes: return ProbeFault::Spikes;
    case Scenario::Drift: return ProbeFault::Drift;
    case Scenario::Disconnected: return ProbeFault::Disconnected;
    case Scenario::Noisy: return ProbeFault::Noisy;
    case Scenario::PowerOnReset: return ProbeFault::PowerOnReset;
    default: return ProbeFault::None;
  }
}

void applyScenario(ColdRoomSim &sim, Scenario s, uint8_t probe, float driftRate) {
  switch (s) {
    case Scenario::Normal: break;
    case Scenario::CoolingFailure: sim.setCoolingFailure(true); break;
    case Scenario::DoorLeftOpen: sim.setDoorHeldOpen(true); break;
    default: sim.setProbeFault(probe, faultOf(s), driftRate); break;
  }
}

struct WindowRecord {
  WindowFeatureVector features;
  RuleEvidence rules;
};

// Runs one observation window through the probe rules and feature builder.
WindowRecord runWindow(ColdRoomSim &sim, ProbeRules rules[2], float offsetC) {
  WindowFeatures window;
  WindowRecord rec;
  while (!window.complete()) {
    const ProbeSample s = sim.step();
    const ProbeRuleState ra = rules[0].update(s.a);
    const ProbeRuleState rb = rules[1].update(s.b);
    rec.rules.faultA = rec.rules.faultA || ra.disconnected || ra.spike || ra.stuck;
    rec.rules.faultB = rec.rules.faultB || rb.disconnected || rb.spike || rb.stuck;
    window.add(s.a, ra.valid, s.b, rb.valid);
  }
  rec.features = window.compute(offsetC);
  return rec;
}

struct Rng {
  uint32_t s;
  explicit Rng(uint32_t seed) : s(seed ? seed : 1) {}
  uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
  float uniform(float lo, float hi) { return lo + (hi - lo) * ((next() >> 8) / 16777216.0f); }
  int range(int lo, int hiInclusive) { return lo + static_cast<int>(next() % (hiInclusive - lo + 1)); }
};

// ---------------------------------------------------------------- dataset

int commandDataset(const char *path, int episodes, uint32_t seed) {
  Rng rng(seed);
  std::ofstream out(path);
  out << "episode,scenario,window,label,rule_fault,invalid_fraction,disagreement_c,"
         "disagreement_std_c,slope_c_per_window,max_step_c,activity_ratio,level_deviation_c\n";

  const Scenario kinds[] = {Scenario::Normal, Scenario::Normal, Scenario::Normal,
                            Scenario::CoolingFailure, Scenario::DoorLeftOpen,
                            Scenario::Stuck, Scenario::Spikes, Scenario::Drift,
                            Scenario::Disconnected, Scenario::Noisy, Scenario::PowerOnReset};
  const int kindCount = sizeof(kinds) / sizeof(kinds[0]);
  long rows = 0;

  for (int e = 0; e < episodes; ++e) {
    const Scenario sc = kinds[rng.range(0, kindCount - 1)];
    ColdRoomSim sim(rng.next(), rng.uniform(18.0f, 32.0f));
    ProbeRules rules[2];
    BaselineTracker baseline(OffsetTracking::Gated);

    // Settle and commission.
    for (int w = 0; w < 2; ++w) runWindow(sim, rules, 0.0f);
    for (int w = 0; w < MonitorConfig::COMMISSIONING_WINDOWS; ++w) {
      const WindowRecord rec = runWindow(sim, rules, 0.0f);
      baseline.commissioningWindow(rec.features.rawMeanDifferenceC);
    }

    const int before = rng.range(2, 8);
    const int after = (sc == Scenario::Normal) ? 0 : rng.range(6, 12);
    const uint8_t probe = static_cast<uint8_t>(rng.range(0, 1));
    const float driftRate = rng.uniform(0.01f, 0.04f);

    for (int w = 0; w < before + after; ++w) {
      if (w == before) applyScenario(sim, sc, probe, driftRate);
      const WindowRecord rec = runWindow(sim, rules, baseline.offsetC());
      int label = (w < before) ? 0 : labelOf(sc);

      // A drifting probe is not yet distinguishable while its offset is small.
      if (sc == Scenario::Drift && w >= before) {
        const float drift = driftRate * MonitorConfig::WINDOW_SAMPLES * (w - before + 1);
        if (drift < 0.75f) label = -1;
      }
      if (label == 0) baseline.update(rec.features.rawMeanDifferenceC, true);
      if (label < 0) continue;

      out << e << ',' << scenarioName(sc) << ',' << w << ',' << label << ','
          << (rec.rules.any() ? 1 : 0);
      for (size_t i = 0; i < FEATURE_COUNT; ++i) out << ',' << rec.features.values[i];
      out << '\n';
      ++rows;
    }
  }
  std::printf("Wrote %ld windows from %d episodes to %s\n", rows, episodes, path);
  return 0;
}

// ------------------------------------------------------------- evaluation

enum class Method { Threshold6, Threshold, RulesThreshold, ModelOnly, HybridImmediate, Hybrid };
const Method kMethods[] = {Method::Threshold6, Method::Threshold, Method::RulesThreshold, Method::ModelOnly,
                           Method::HybridImmediate, Method::Hybrid};
const char *methodName(Method m) {
  switch (m) {
    case Method::Threshold6: return "threshold_6c";
    case Method::Threshold: return "threshold_8c";
    case Method::RulesThreshold: return "rules_plus_threshold";
    case Method::ModelOnly: return "classifier_only";
    case Method::HybridImmediate: return "hybrid_no_confirmation";
    case Method::Hybrid: return "hybrid_with_confirmation";
  }
  return "?";
}

constexpr float ALARM_LEVEL_C = 8.0f;
constexpr int SLOW_DRIFT_WINDOWS = 72;   // six cold-room hours after onset

// Per-method state for one episode. Returns the confirmed condition for the
// window: 0 none, 1 sensor fault, 2 environmental anomaly.
struct MethodState {
  Method method;
  uint8_t anomalyCount = 0;
  DetectionDecision decision;

  int step(const WindowRecord &rec, const ClassifierResult &model) {
    const float level = rec.features.values[6] + MonitorConfig::SETPOINT_C;
    switch (method) {
      case Method::Threshold6:
      case Method::Threshold:
      case Method::RulesThreshold: {
        if (method == Method::RulesThreshold && rec.rules.any()) {
          anomalyCount = 0;
          return 1;
        }
        const float limit = method == Method::Threshold6 ? 6.0f : ALARM_LEVEL_C;
        anomalyCount = level > limit ? anomalyCount + 1 : 0;
        return anomalyCount >= MonitorConfig::CONFIRMATION_WINDOWS ? 2 : 0;
      }
      case Method::ModelOnly:
        if (!model.valid || model.confidence < MonitorConfig::MIN_CLASS_CONFIDENCE) return 0;
        return static_cast<int>(model.condition);
      case Method::HybridImmediate:
        if (rec.rules.any()) return 1;
        if (!model.valid || model.confidence < MonitorConfig::MIN_CLASS_CONFIDENCE) return 0;
        return static_cast<int>(model.condition);
      case Method::Hybrid: {
        const MonitorDecision d = decision.evaluate(rec.rules, model);
        if (d.state == MonitorState::SensorFaultConfirmed) return 1;
        if (d.state == MonitorState::AnomalyConfirmed) return 2;
        return 0;
      }
    }
    return 0;
  }
};

ClassifierResult classify(const FloatMlp &mlp, const WindowRecord &rec) {
  const std::vector<float> p = mlp.predict(rec.features.values);
  size_t best = 0;
  for (size_t i = 1; i < p.size(); ++i) if (p[i] > p[best]) best = i;
  ClassifierResult r;
  r.valid = true;
  r.condition = static_cast<Condition>(best);
  r.confidence = p[best];
  return r;
}

struct Outcome {
  int detected = 0, misattributed = 0, missed = 0, falseAlarmsBefore = 0;
  std::vector<float> latencyMin;
};

struct EpisodeConfig {
  Scenario scenario;
  int before;
  int after;
  uint8_t probe;
  float driftRate;
  float creep;
  OffsetTracking tracking;
};

// Runs one closed-loop episode. The deployed hybrid pipeline drives the
// baseline tracker; every method sees the same windows.
void runEpisode(const FloatMlp &mlp, uint32_t simSeed, float ambient,
                const EpisodeConfig &cfg, std::map<std::string, Outcome> &outcomes,
                std::map<std::string, int> &alarmEvents) {
  ColdRoomSim sim(simSeed, ambient);
  sim.setOffsetCreep(cfg.creep);
  ProbeRules rules[2];
  BaselineTracker baseline(cfg.tracking);

  for (int w = 0; w < 2; ++w) runWindow(sim, rules, 0.0f);
  for (int w = 0; w < MonitorConfig::COMMISSIONING_WINDOWS; ++w) {
    baseline.commissioningWindow(runWindow(sim, rules, 0.0f).features.rawMeanDifferenceC);
  }

  std::vector<MethodState> states;
  for (Method m : kMethods) states.push_back(MethodState{m, 0, DetectionDecision{}});
  std::vector<int> firstResult(states.size(), -1);
  std::vector<int> firstWindow(states.size(), -1);
  std::vector<int> previous(states.size(), 0);
  std::vector<int> earlyAlarm(states.size(), 0);

  const int truth = labelOf(cfg.scenario);
  for (int w = 0; w < cfg.before + cfg.after; ++w) {
    if (w == cfg.before) applyScenario(sim, cfg.scenario, cfg.probe, cfg.driftRate);
    const WindowRecord rec = runWindow(sim, rules, baseline.offsetC());
    const ClassifierResult model = classify(mlp, rec);

    for (size_t k = 0; k < states.size(); ++k) {
      const int result = states[k].step(rec, model);
      if (result != 0 && previous[k] == 0) {
        ++alarmEvents[methodName(states[k].method)];
        if (w < cfg.before) ++earlyAlarm[k];
      }
      if (w >= cfg.before && result != 0 && firstResult[k] < 0) {
        firstResult[k] = result;
        firstWindow[k] = w - cfg.before + 1;
      }
      previous[k] = result;
    }

    // The baseline may only move on windows the deployed pipeline treats as normal.
    const bool judgedNormal = !rec.rules.any() && model.condition == Condition::Normal &&
                              model.confidence >= MonitorConfig::MIN_CLASS_CONFIDENCE;
    baseline.update(rec.features.rawMeanDifferenceC, judgedNormal);
  }

  for (size_t k = 0; k < states.size(); ++k) {
    Outcome &o = outcomes[methodName(states[k].method)];
    o.falseAlarmsBefore += earlyAlarm[k];
    if (truth == 0) continue;
    if (firstResult[k] < 0) {
      ++o.missed;
    } else if (firstResult[k] == truth) {
      ++o.detected;
      o.latencyMin.push_back(firstWindow[k] * 5.0f);
    } else {
      ++o.misattributed;
    }
  }
}

float median(std::vector<float> v) {
  if (v.empty()) return -1.0f;
  std::sort(v.begin(), v.end());
  const size_t n = v.size();
  return n % 2 ? v[n / 2] : 0.5f * (v[n / 2 - 1] + v[n / 2]);
}

int commandEvaluate(const char *modelPath, const char *jsonPath, uint32_t seed) {
  FloatMlp mlp;
  mlp.load(modelPath);
  Rng rng(seed);
  std::ofstream json(jsonPath);
  json << "{\n";

  // 1. Detection of each abnormal scenario.
  const Scenario abnormal[] = {Scenario::CoolingFailure, Scenario::DoorLeftOpen, Scenario::Stuck,
                               Scenario::Spikes, Scenario::Drift, Scenario::Disconnected,
                               Scenario::Noisy, Scenario::PowerOnReset};
  const int perScenario = 50;
  json << "  \"scenarios\": {\n";
  std::printf("\nScenario detection (%d episodes each, 12 windows after onset)\n", perScenario);
  bool firstScenario = true;
  for (Scenario sc : abnormal) {
    std::map<std::string, Outcome> outcomes;
    std::map<std::string, int> events;
    for (int e = 0; e < perScenario; ++e) {
      EpisodeConfig cfg{sc, rng.range(2, 6), 12, static_cast<uint8_t>(rng.range(0, 1)),
                        rng.uniform(0.01f, 0.04f), 0.0f, OffsetTracking::Gated};
      runEpisode(mlp, rng.next(), rng.uniform(18.0f, 32.0f), cfg, outcomes, events);
    }
    json << (firstScenario ? "" : ",\n") << "    \"" << scenarioName(sc) << "\": {";
    firstScenario = false;
    std::printf("  %-20s", scenarioName(sc));
    bool firstMethod = true;
    for (Method m : kMethods) {
      const Outcome &o = outcomes[methodName(m)];
      json << (firstMethod ? "" : ", ") << "\"" << methodName(m) << "\": {\"detected\": "
           << o.detected << ", \"misattributed\": " << o.misattributed << ", \"missed\": "
           << o.missed << ", \"median_latency_min\": " << median(o.latencyMin) << "}";
      firstMethod = false;
      std::printf(" | %s %2d/%2d/%2d %5.1f", methodName(m), o.detected, o.misattributed,
                  o.missed, median(o.latencyMin));
    }
    json << "}";
    std::printf("\n");
  }
  json << "\n  },\n";

  // 2. False alarms during long normal operation (24 cold-room hours).
  const int normalEpisodes = 30;
  const int windowsPerDay = 24 * 60 / 5;
  std::map<std::string, Outcome> nOutcomes;
  std::map<std::string, int> nEvents;
  for (int e = 0; e < normalEpisodes; ++e) {
    EpisodeConfig cfg{Scenario::Normal, windowsPerDay, 0, 0, 0.0f, 0.0f, OffsetTracking::Gated};
    runEpisode(mlp, rng.next(), rng.uniform(18.0f, 32.0f), cfg, nOutcomes, nEvents);
  }
  json << "  \"false_alarms_per_24h\": {";
  std::printf("\nFalse alarms per 24 cold-room hours (%d normal days)\n", normalEpisodes);
  bool firstMethod = true;
  for (Method m : kMethods) {
    const float rate = static_cast<float>(nEvents[methodName(m)]) / normalEpisodes;
    json << (firstMethod ? "" : ", ") << "\"" << methodName(m) << "\": " << rate;
    firstMethod = false;
    std::printf("  %-26s %.2f\n", methodName(m), rate);
  }
  json << "},\n";

  // 3. Concept drift: legitimate offset creep versus a drifting probe.
  const OffsetTracking modes[] = {OffsetTracking::Fixed, OffsetTracking::Gated, OffsetTracking::Ungated};
  const char *modeNames[] = {"fixed", "gated", "ungated"};
  const float creepPerSample = 1.0f / (24.0f * 360.0f);  // 1.0 C over 24 h
  json << "  \"drift_study\": {";
  std::printf("\nDrift study (hybrid with confirmation)\n");
  const float slowRates[] = {0.0003f, 0.001f};   // C per sample: about 2.6 and 8.6 C per day
  for (int k = 0; k < 3; ++k) {
    std::map<std::string, Outcome> cOut;
    std::map<std::string, int> cEv;
    Rng local(seed + 101);
    for (int e = 0; e < normalEpisodes; ++e) {
      EpisodeConfig cfg{Scenario::Normal, windowsPerDay, 0, 1, 0.0f, creepPerSample, modes[k]};
      runEpisode(mlp, local.next(), local.uniform(18.0f, 32.0f), cfg, cOut, cEv);
    }
    const float fa = static_cast<float>(cEv["hybrid_with_confirmation"]) / normalEpisodes;
    json << (k ? ", " : "") << "\"" << modeNames[k] << "\": {\"creep_false_alarms_per_24h\": " << fa;
    std::printf("  %-8s creep false alarms/24h %.2f", modeNames[k], fa);
    for (float rate : slowRates) {
      std::map<std::string, Outcome> dOut;
      std::map<std::string, int> dEv;
      Rng driftRng(seed + 202);
      for (int e = 0; e < perScenario; ++e) {
        EpisodeConfig cfg{Scenario::Drift, 4, SLOW_DRIFT_WINDOWS,
                          static_cast<uint8_t>(driftRng.range(0, 1)), rate, 0.0f, modes[k]};
        runEpisode(mlp, driftRng.next(), driftRng.uniform(18.0f, 32.0f), cfg, dOut, dEv);
      }
      const Outcome &d = dOut["hybrid_with_confirmation"];
      json << ", \"drift_" << rate << "_detected\": " << d.detected << ", \"drift_" << rate
           << "_missed\": " << d.missed << ", \"drift_" << rate << "_median_latency_min\": "
           << median(d.latencyMin);
      std::printf(" | drift %.4f C/sample: %d/%d detected, median %.0f min", rate, d.detected,
                  perScenario, median(d.latencyMin));
    }
    json << "}";
    std::printf("\n");
  }
  json << "}\n}\n";
  return 0;
}

}  // namespace

int main(int argc, char **argv) {
  if (argc >= 5 && std::string(argv[1]) == "dataset") {
    return commandDataset(argv[2], std::atoi(argv[3]), static_cast<uint32_t>(std::strtoul(argv[4], nullptr, 10)));
  }
  if (argc >= 5 && std::string(argv[1]) == "evaluate") {
    return commandEvaluate(argv[2], argv[3], static_cast<uint32_t>(std::strtoul(argv[4], nullptr, 10)));
  }
  std::fprintf(stderr,
               "usage:\n  cold_room_lab dataset <out.csv> <episodes> <seed>\n"
               "  cold_room_lab evaluate <float_model.txt> <results.json> <seed>\n");
  return 1;
}
