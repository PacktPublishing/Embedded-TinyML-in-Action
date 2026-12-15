// Chapter 4: Preparing data pipelines for on-device learning.
//
// A greenhouse node samples temperature and humidity every 30
// seconds. Each reading is validated and cleaned, stored as
// int16 tenths in a sliding window, and summarised every five
// minutes into a 13-value feature vector for the detector in
// Chapter 5.

#include <Arduino.h>
#include <math.h>

#include "config.h"
#include "greenhouse_sim.h"
#include "sample_cleaner.h"
#include "sim_controls.h"
#include "window_features.h"

GreenhouseSim greenhouse(Config::SIMULATION_SEED,
                         Config::START_HOUR);
SimControls controls;
SampleCleaner cleaner;
WindowFeatureExtractor extractor;

uint32_t lastSampleMs = 0;
uint32_t windowNumber = 0;
uint32_t rejectedInWindow[4] = {};

const char *reasonName(RejectReason r) {
  switch (r) {
    case RejectReason::FailedRead: return "failed read";
    case RejectReason::OutOfRange: return "out of range";
    case RejectReason::ImplausibleStep:
      return "implausible step";
    default: return "none";
  }
}

// Runs one simulated day through the pipeline and reports the
// cost per sample, the cost of each feature path, and whether
// the incremental features match a full recomputation.
void runBenchmark() {
  GreenhouseSim sim(Config::SIMULATION_SEED + 1);
  SampleCleaner benchCleaner;
  WindowFeatureExtractor bench;
  FeatureVector fast;
  FeatureVector slow;
  uint32_t pushUs = 0;
  uint32_t fastUs = 0;
  uint32_t slowUs = 0;
  uint32_t windows = 0;
  float worst = 0.0f;

  for (uint32_t i = 0; i < Config::BENCHMARK_SAMPLES; ++i) {
    const ClimateSample raw = sim.step();
    uint32_t t0 = micros();
    const CleanSample clean =
        benchCleaner.clean(raw.temperatureC, raw.humidityPct);
    bool ready = false;
    if (benchCleaner.hasReference()) ready = bench.push(clean);
    pushUs += micros() - t0;
    if (!ready) continue;

    t0 = micros();
    bench.features(sim.hourOfDay(), fast);
    fastUs += micros() - t0;
    t0 = micros();
    bench.recompute(sim.hourOfDay(), slow);
    slowUs += micros() - t0;
    for (uint8_t f = 0; f < FeatureVector::SIZE; ++f) {
      worst =
          fmaxf(worst, fabsf(fast.values[f] - slow.values[f]));
    }
    ++windows;
  }

  Serial.println("Pipeline benchmark (one simulated day):");
  Serial.printf(
      "  Samples:                   %lu\n",
      static_cast<unsigned long>(Config::BENCHMARK_SAMPLES));
  Serial.printf(
      "  Clean and push per sample: %.2f us\n",
      static_cast<float>(pushUs) / Config::BENCHMARK_SAMPLES);
  Serial.printf(
      "  Incremental features:      %.1f us per window\n",
      static_cast<float>(fastUs) / windows);
  Serial.printf(
      "  Recomputed features:       %.1f us per window\n",
      static_cast<float>(slowUs) / windows);
  Serial.printf("  Largest feature difference: %.6f\n", worst);
  Serial.printf("  Cleaner state:   %u bytes\n",
                static_cast<unsigned>(sizeof(SampleCleaner)));
  Serial.printf(
      "  Window state:    %u bytes\n",
      static_cast<unsigned>(sizeof(WindowFeatureExtractor)));
  Serial.printf("  Feature vector:  %u bytes\n",
                static_cast<unsigned>(sizeof(FeatureVector)));
}

void reportWindow(const FeatureVector &f) {
  const uint32_t minute = greenhouse.minuteOfDay();
  const unsigned hh = minute / 60;
  const unsigned mm = minute % 60;
  Serial.printf("\n--- Window %lu (%02u:%02u) ---\n",
                static_cast<unsigned long>(++windowNumber), hh,
                mm);
  Serial.printf(
      "Temperature: mean %.2f std %.2f min %.1f "
      "max %.1f slope %+.2f C/h\n",
      f.values[T_MEAN], f.values[T_STD], f.values[T_MIN],
      f.values[T_MAX], f.values[T_SLOPE]);
  Serial.printf(
      "Humidity:    mean %.2f std %.2f min %.1f "
      "max %.1f slope %+.2f %%/h\n",
      f.values[RH_MEAN], f.values[RH_STD], f.values[RH_MIN],
      f.values[RH_MAX], f.values[RH_SLOPE]);
  // Rejections since the previous window (one hop of samples).
  Serial.printf(
      "Rejected:    %lu failed, %lu out of range, %lu steps\n",
      static_cast<unsigned long>(rejectedInWindow[1]),
      static_cast<unsigned long>(rejectedInWindow[2]),
      static_cast<unsigned long>(rejectedInWindow[3]));
  if (rejectedInWindow[3] > 0) {
    Serial.printf(
        "Spikes removed: %lu\n",
        static_cast<unsigned long>(rejectedInWindow[3]));
  }
  const float held = f.values[HELD_FRACTION];
  Serial.printf("Data quality: %s (%.0f%% of window held)\n",
                held >= Config::DEGRADED_HELD_FRACTION
                    ? "DEGRADED"
                    : "GOOD",
                held * 100.0f);
  for (uint32_t &count : rejectedInWindow) count = 0;
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
  controls.begin();
  Serial.println("Chapter 4 greenhouse data pipeline ready.");
  runBenchmark();
  Serial.println(
      "Window: 20 samples (10 minutes), "
      "new window every 10 samples");
}

void loop() {
  const uint32_t nowMs = millis();
  if (nowMs - lastSampleMs < Config::SAMPLE_PERIOD_MS) return;
  lastSampleMs = nowMs;

  controls.apply(greenhouse);
  const ClimateSample raw = greenhouse.step();
  const CleanSample clean =
      cleaner.clean(raw.temperatureC, raw.humidityPct);
  ++rejectedInWindow[static_cast<uint8_t>(
      cleaner.lastReason())];
  if (!cleaner.hasReference()) return;

  if (extractor.push(clean)) {
    FeatureVector features;
    extractor.features(greenhouse.hourOfDay(), features);
    reportWindow(features);
  }
}
