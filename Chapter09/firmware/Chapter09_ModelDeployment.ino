// Chapter 9: Deploying TinyML models on microcontroller
// platforms.
//
// Deploys the Chapter 5 greenhouse autoencoder, with the
// Chapter 8 behaviour autoencoder resident beside it. At
// start-up the firmware checks every model against its
// manifest, measures the smallest arena each needs, compares
// its outputs with Python's, times its inference, and (in the
// diagnostic build) runs a catalogue of deliberately broken
// deployments. It then runs the Chapter 5 greenhouse monitor.

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include "config.h"
#include "deployment_checks.h"
#include "greenhouse_manifest.h"
#include "greenhouse_parity.h"
#include "greenhouse_sim.h"
#include "model_runner.h"
#include "sample_cleaner.h"
#include "sim_controls.h"
#include "window_features.h"
#if DEPLOY_SECOND_MODEL
#include "behaviour_manifest.h"
#include "behaviour_parity.h"
#endif
#if RUN_FAULT_CATALOGUE
#include "fault_catalogue.h"
#endif
#if USE_ALL_OPS_RESOLVER
#include "tensorflow/lite/micro/all_ops_resolver.h"
#else
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#endif

// Operator resolver: only what the deployed models use.
#if USE_ALL_OPS_RESOLVER
tflite::AllOpsResolver resolver;
#else
tflite::MicroMutableOpResolver<1> resolver;
#endif

alignas(16) uint8_t
    greenhouseArena[Config::GREENHOUSE_ARENA_BYTES];
ModelRunner greenhouseModel;
#if DEPLOY_SECOND_MODEL
alignas(16) uint8_t
    behaviourArena[Config::BEHAVIOUR_ARENA_BYTES];
ModelRunner behaviourModel;
#endif
#if RUN_FAULT_CATALOGUE || RUN_ARENA_SWEEP
alignas(16) uint8_t scratchArena[Config::SCRATCH_ARENA_BYTES];
#endif

GreenhouseSim greenhouse(Config::SIMULATION_SEED,
                         Config::START_HOUR);
SimControls controls;
SampleCleaner cleaner;
WindowFeatureExtractor extractor;
uint8_t rangeRun = 0;
uint8_t modelRun = 0;
bool alarmActive = false;
bool deployed = false;
uint32_t lastSampleMs = 0;
uint32_t windowNumber = 0;

void printManifest(const ModelManifest &m) {
  Serial.printf(
      "Model %s v%s: %u bytes, CRC-32 %08lx, %u inputs, "
      "%u outputs, threshold %.4f\n",
      m.name, m.version, static_cast<unsigned>(m.length),
      static_cast<unsigned long>(m.crc32), m.inputs, m.outputs,
      m.threshold);
}

// Starts a model and reports the result of every deployment
// check.
bool deploy(ModelRunner &runner, const ModelManifest &m,
            uint8_t *arena, size_t arenaBytes) {
  printManifest(m);
  const uint32_t heapBefore = ESP.getFreeHeap();
  const uint32_t t0 = micros();
  const RunnerStatus s =
      runner.begin(m, resolver, arena, arenaBytes);
  const uint32_t beginUs = micros() - t0;
  Serial.printf("  begin(): %s in %lu us", statusName(s),
                static_cast<unsigned long>(beginUs));
  if (s == RunnerStatus::MissingOperator) {
    Serial.printf(" (%s)", runner.missingOperator());
  }
  Serial.println();
  if (s != RunnerStatus::Ok) return false;
  Serial.printf(
      "  arena: %u of %u bytes used, interpreter heap %lu "
      "bytes\n",
      static_cast<unsigned>(runner.arenaUsedBytes()),
      static_cast<unsigned>(arenaBytes),
      static_cast<unsigned long>(heapBefore -
                                 ESP.getFreeHeap()));
  return true;
}

template <typename Parity>
void standardisedRows(const ModelManifest &m, float *out) {
  for (size_t i = 0; i < Parity::COUNT; ++i) {
    for (size_t k = 0; k < Parity::FEATURES; ++k) {
      out[i * Parity::FEATURES + k] =
          (Parity::raw(i, k) - m.featureMean[k]) /
          m.featureScale[k];
    }
  }
}

void printTiming(const char *label, const TimingStats &t) {
  Serial.printf(
      "  %s inference: first %lu us, min %lu, median %lu, "
      "max %lu us\n",
      label, static_cast<unsigned long>(t.firstUs),
      static_cast<unsigned long>(t.minUs),
      static_cast<unsigned long>(t.medianUs),
      static_cast<unsigned long>(t.maxUs));
}

void runDeploymentChecks() {
  const uint32_t stackStart =
      uxTaskGetStackHighWaterMark(nullptr);
  Serial.printf("Resolver: %s\n",
                USE_ALL_OPS_RESOLVER
                    ? "AllOpsResolver (every kernel)"
                    : "FullyConnected only");

#if RUN_ARENA_SWEEP
  // Smallest arena each model needs (desktop build only).
  Serial.printf("Minimum arena: greenhouse %u bytes",
                static_cast<unsigned>(minimumArena(
                    GreenhouseManifest::MANIFEST, resolver,
                    scratchArena, sizeof(scratchArena))));
#if DEPLOY_SECOND_MODEL
  Serial.printf(", behaviour %u bytes",
                static_cast<unsigned>(minimumArena(
                    BehaviourManifest::MANIFEST, resolver,
                    scratchArena, sizeof(scratchArena))));
#endif
  Serial.println();
#endif

  static float ghRows[GreenhouseParity::COUNT *
                      GreenhouseParity::FEATURES];
  standardisedRows<GreenhouseParity>(
      GreenhouseManifest::MANIFEST, ghRows);
  deployed =
      deploy(greenhouseModel, GreenhouseManifest::MANIFEST,
             greenhouseArena, sizeof(greenhouseArena));
  if (deployed) {
    printTiming("greenhouse",
                measureInference(greenhouseModel, ghRows,
                                 GreenhouseParity::COUNT,
                                 Config::TIMING_RUNS));
    const float thr = GreenhouseManifest::MANIFEST.threshold;
    printParity("greenhouse", checkParity<GreenhouseParity>(
                                  greenhouseModel, thr, thr));
  }

#if DEPLOY_SECOND_MODEL
  static float bhRows[BehaviourParity::COUNT *
                      BehaviourParity::FEATURES];
  standardisedRows<BehaviourParity>(BehaviourManifest::MANIFEST,
                                    bhRows);
  if (deploy(behaviourModel, BehaviourManifest::MANIFEST,
             behaviourArena, sizeof(behaviourArena))) {
    printTiming("behaviour",
                measureInference(behaviourModel, bhRows,
                                 BehaviourParity::COUNT,
                                 Config::TIMING_RUNS));
    const float thr = BehaviourManifest::MANIFEST.threshold;
    printParity("behaviour", checkParity<BehaviourParity>(
                                 behaviourModel, thr, thr));
  }
#endif

#if RUN_FAULT_CATALOGUE
  // Cost of re-creating an interpreter, as when two models take
  // turns in one shared arena.
  ModelRunner probe;
  uint32_t total = 0;
  for (int i = 0; i < Config::ALLOCATION_RUNS; ++i) {
    const uint32_t t0 = micros();
    probe.begin(GreenhouseManifest::MANIFEST, resolver,
                scratchArena, sizeof(scratchArena));
    total += micros() - t0;
    probe.end();
  }
  Serial.printf(
      "Re-creating the greenhouse interpreter: %lu us "
      "on average\n",
      static_cast<unsigned long>(total /
                                 Config::ALLOCATION_RUNS));
  runFaultCatalogue(scratchArena, sizeof(scratchArena));
#endif

  const uint32_t stackEnd =
      uxTaskGetStackHighWaterMark(nullptr);
  Serial.printf(
      "Loop task stack: %lu bytes free at start, %lu "
      "bytes at the lowest point\n",
      static_cast<unsigned long>(stackStart),
      static_cast<unsigned long>(stackEnd));
  Serial.printf("Free heap after deployment: %lu bytes\n",
                static_cast<unsigned long>(ESP.getFreeHeap()));
}

void scoreWindow(const FeatureVector &f) {
  const bool range = f.values[T_MEAN] < Config::T_MEAN_MIN ||
                     f.values[T_MEAN] > Config::T_MEAN_MAX ||
                     f.values[RH_MEAN] < Config::RH_MEAN_MIN ||
                     f.values[RH_MEAN] > Config::RH_MEAN_MAX;
  const ModelOutput out = greenhouseModel.score(f.values);
  const bool flagged =
      out.valid &&
      out.score > GreenhouseManifest::MANIFEST.threshold;
  rangeRun = range ? rangeRun + 1 : 0;
  modelRun = flagged ? modelRun + 1 : 0;
  const bool rangeOk = rangeRun >= Config::CONFIRMATION_WINDOWS;
  const bool modelOk = modelRun >= Config::CONFIRMATION_WINDOWS;

  const uint32_t minute = greenhouse.minuteOfDay();
  Serial.printf(
      "Window %lu (%02u:%02u): %.2f C %.1f %%RH, range %s, "
      "model %.4f %s (%lu us)\n",
      static_cast<unsigned long>(++windowNumber),
      static_cast<unsigned>(minute / 60),
      static_cast<unsigned>(minute % 60), f.values[T_MEAN],
      f.values[RH_MEAN], range ? "flag" : "ok", out.score,
      flagged ? "flag" : "ok",
      static_cast<unsigned long>(out.inferenceUs));
  const bool alarm = rangeOk || modelOk;
  if (alarm && !alarmActive) {
    Serial.printf("ALARM: %s\n",
                  rangeOk ? "range threshold" : "autoencoder");
  }
  alarmActive = alarm;
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
#if !USE_ALL_OPS_RESOLVER
  resolver.AddFullyConnected();
#endif
  controls.begin();
  Serial.println("Chapter 9 model deployment ready.");
  runDeploymentChecks();
  Serial.println(deployed ? "Greenhouse monitor running."
                          : "Greenhouse model not deployed.");
}

void loop() {
  const uint32_t nowMs = millis();
  if (nowMs - lastSampleMs < Config::SAMPLE_PERIOD_MS) return;
  lastSampleMs = nowMs;
  controls.apply(greenhouse);
  const ClimateSample raw = greenhouse.step();
  const CleanSample clean =
      cleaner.clean(raw.temperatureC, raw.humidityPct);
  if (!cleaner.hasReference()) return;
  if (!extractor.push(clean)) return;
  FeatureVector features;
  extractor.features(greenhouse.hourOfDay(), features);
  if (deployed) scoreWindow(features);
}
