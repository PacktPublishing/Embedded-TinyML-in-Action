// Chapter 5: Lightweight models for anomaly detection on
// microcontrollers.
//
// The Chapter 4 greenhouse pipeline produces one feature vector
// every five simulated minutes. Four detectors score each
// window: a range threshold, a rolling z-score, a decision
// tree, and an INT8 autoencoder. The monitor raises an alarm
// when the range threshold or the autoencoder confirms an
// anomaly.

#include <Arduino.h>
#include <math.h>

#include "autoencoder_runner.h"
#include "config.h"
#include "detector_params.h"
#include "detectors.h"
#include "greenhouse_sim.h"
#include "model_data.h"
#include "parity_vectors.h"
#include "sample_cleaner.h"
#include "sim_controls.h"
#include "window_features.h"

GreenhouseSim greenhouse(Config::SIMULATION_SEED,
                         Config::START_HOUR);
SimControls controls;
SampleCleaner cleaner;
WindowFeatureExtractor extractor;

RangeDetector rangeDetector;
ZScoreDetector zDetector;
AutoencoderRunner autoencoder;
alignas(16) uint8_t arena[Config::ARENA_BYTES];

Confirmation rangeConfirm(Config::CONFIRMATION_WINDOWS);
Confirmation zConfirm(Config::CONFIRMATION_WINDOWS);
Confirmation treeConfirm(Config::CONFIRMATION_WINDOWS);
Confirmation aeConfirm(Config::CONFIRMATION_WINDOWS);

const ModelSpec MODEL = {
    "INT8 autoencoder",
    ModelData::AUTOENCODER_INT8,
    ModelData::AUTOENCODER_INT8_LEN,
    true,
    ModelData::INPUT_SCALE,
    ModelData::INPUT_ZERO_POINT,
    ModelData::OUTPUT_SCALE,
    ModelData::OUTPUT_ZERO_POINT,
};

uint32_t lastSampleMs = 0;
uint32_t windowNumber = 0;
bool modelReady = false;
bool alarmActive = false;

// Average cost of each detector over the parity windows.
void benchmarkDetectors() {
  FeatureVector f;
  float x[FeatureVector::SIZE];
  uint32_t rangeUs = 0, zUs = 0, treeUs = 0, aeUs = 0;
  ZScoreDetector z;
  volatile bool sink = false;
  for (int run = 0; run < Config::BENCHMARK_RUNS; ++run) {
    const size_t i = run % Parity::COUNT;
    for (uint8_t k = 0; k < FeatureVector::SIZE; ++k) {
      f.values[k] = Parity::RAW_FEATURES[i][k];
    }
    uint32_t t0 = micros();
    sink = sink ^ rangeDetector.flag(f);
    rangeUs += micros() - t0;
    t0 = micros();
    sink = sink ^ z.flag(z.score(f));
    zUs += micros() - t0;
    t0 = micros();
    standardise(f, x);
    sink = sink ^ treeFlag(x);
    treeUs += micros() - t0;
    t0 = micros();
    standardise(f, x);
    sink = sink ^ autoencoder.score(x).valid;
    aeUs += micros() - t0;
  }
  const float runs = Config::BENCHMARK_RUNS;
  Serial.printf("Detector cost per window (%d runs):\n",
                Config::BENCHMARK_RUNS);
  Serial.printf("  Range threshold: %.2f us\n", rangeUs / runs);
  Serial.printf("  Rolling z-score: %.2f us\n", zUs / runs);
  Serial.printf("  Decision tree:   %.2f us\n", treeUs / runs);
  Serial.printf("  Autoencoder:     %.1f us\n", aeUs / runs);
  Serial.printf(
      "Model: %u bytes, arena used %u bytes\n",
      static_cast<unsigned>(MODEL.length),
      static_cast<unsigned>(autoencoder.arenaUsedBytes()));
}

// Compares the device with the Python TensorFlow Lite results.
// The ESP32 kernels may round differently from the Python
// reference kernels by one step per layer, so the check
// requires every decision to match and allows small output
// differences.
void checkParity() {
  float x[FeatureVector::SIZE];
  FeatureVector f;
  size_t sameDecision = 0, treeSame = 0, identical = 0;
  int largestStep = 0;
  float worst = 0.0f;
  for (size_t i = 0; i < Parity::COUNT; ++i) {
    for (uint8_t k = 0; k < FeatureVector::SIZE; ++k) {
      f.values[k] = Parity::RAW_FEATURES[i][k];
    }
    standardise(f, x);
    const float s = autoencoder.score(x).score;
    for (uint8_t k = 0; k < FeatureVector::SIZE; ++k) {
      const int step = abs(autoencoder.rawOutput(k) -
                           Parity::INT8_OUTPUT[i][k]);
      if (step == 0) ++identical;
      if (step > largestStep) largestStep = step;
    }
    worst = fmaxf(worst, fabsf(s - Parity::INT8_SCORE[i]));
    const float thr = DetectorParams::AE_THRESHOLD;
    if ((s > thr) == (Parity::INT8_SCORE[i] > thr))
      ++sameDecision;
    if (treeFlag(x) == Parity::TREE_FLAG[i]) ++treeSame;
  }
  const bool pass = sameDecision == Parity::COUNT &&
                    treeSame == Parity::COUNT &&
                    largestStep <= Config::PARITY_MAX_STEP;
  Serial.printf(
      "Parity check: autoencoder %u/%u decisions, "
      "%u/%u outputs identical (largest step %d, "
      "score difference %.4f); tree %u/%u: %s\n",
      static_cast<unsigned>(sameDecision),
      static_cast<unsigned>(Parity::COUNT),
      static_cast<unsigned>(identical),
      static_cast<unsigned>(Parity::COUNT *
                            FeatureVector::SIZE),
      largestStep, worst, static_cast<unsigned>(treeSame),
      static_cast<unsigned>(Parity::COUNT),
      pass ? "PASS" : "FAIL");
}

const char *mark(bool flagged, bool confirmed) {
  if (confirmed) return "CONFIRMED";
  return flagged ? "flag" : "ok";
}

void scoreWindow(const FeatureVector &f) {
  float x[FeatureVector::SIZE];
  standardise(f, x);

  const bool rangeFlag = rangeDetector.flag(f);
  const float z = zDetector.score(f);
  const bool zFlag = zDetector.flag(z);
  const bool tree = treeFlag(x);
  const ScoreResult ae = autoencoder.score(x);
  const bool aeFlag =
      ae.valid && ae.score > DetectorParams::AE_THRESHOLD;

  const bool rangeOk = rangeConfirm.update(rangeFlag);
  const bool zOk = zConfirm.update(zFlag);
  const bool treeOk = treeConfirm.update(tree);
  const bool aeOk = aeConfirm.update(aeFlag);
  const bool alarm = rangeOk || aeOk;

  const uint32_t minute = greenhouse.minuteOfDay();
  Serial.printf("\n--- Window %lu (%02u:%02u) ---\n",
                static_cast<unsigned long>(++windowNumber),
                static_cast<unsigned>(minute / 60),
                static_cast<unsigned>(minute % 60));
  Serial.printf("Climate:     %.2f C, %.1f %%RH\n",
                f.values[T_MEAN], f.values[RH_MEAN]);
  Serial.printf("Range:       %s\n", mark(rangeFlag, rangeOk));
  Serial.printf("Z-score:     %.2f %s\n", z, mark(zFlag, zOk));
  Serial.printf("Tree:        %s\n", mark(tree, treeOk));
  Serial.printf("Autoencoder: %.4f %s (%lu us)\n", ae.score,
                mark(aeFlag, aeOk),
                static_cast<unsigned long>(ae.inferenceUs));
  if (alarm && !alarmActive) {
    Serial.printf("ALARM: %s\n", rangeOk && aeOk
                                     ? "range and autoencoder"
                                 : rangeOk ? "range threshold"
                                           : "autoencoder");
  } else if (!alarm && alarmActive) {
    Serial.println("Alarm cleared");
  }
  alarmActive = alarm;
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
  controls.begin();
  modelReady = autoencoder.begin(MODEL, arena, sizeof(arena));
  Serial.println(
      "Chapter 5 greenhouse anomaly detectors ready.");
  Serial.printf("Autoencoder: %s\n",
                modelReady ? "ready" : "unavailable");
  if (modelReady) {
    checkParity();
    benchmarkDetectors();
  }
  Serial.printf(
      "Thresholds: range T %.1f..%.1f C, RH %.1f..%.1f "
      "%%; z %.2f; autoencoder %.4f\n",
      DetectorParams::T_MEAN_MIN, DetectorParams::T_MEAN_MAX,
      DetectorParams::RH_MEAN_MIN, DetectorParams::RH_MEAN_MAX,
      DetectorParams::Z_THRESHOLD,
      DetectorParams::AE_THRESHOLD);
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
  if (modelReady) scoreWindow(features);
}
