#include "deployment_checks.h"

#include <Arduino.h>

size_t minimumArena(const ModelManifest &manifest,
                    const tflite::MicroOpResolver &resolver,
                    uint8_t *arena, size_t maxBytes) {
  // Binary search in 16-byte steps. Allocation either fits or
  // it does not, so the smallest size that works is well
  // defined.
  ModelRunner probe;
  size_t lo = 0;  // known to fail (in 16-byte units)
  size_t hi = maxBytes / 16;  // assumed to work
  if (probe.begin(manifest, resolver, arena, hi * 16) !=
      RunnerStatus::Ok) {
    return 0;
  }
  probe.end();
  while (hi - lo > 1) {
    const size_t mid = (lo + hi) / 2;
    if (probe.begin(manifest, resolver, arena, mid * 16) ==
        RunnerStatus::Ok) {
      hi = mid;
    } else {
      lo = mid;
    }
    probe.end();
  }
  return hi * 16;
}

TimingStats measureInference(ModelRunner &runner,
                             const float *rows, size_t rowCount,
                             int runs) {
  TimingStats t;
  static uint32_t samples[512];
  const size_t n = runner.manifest().inputs;
  if (runs > 512) runs = 512;
  for (int i = 0; i < runs; ++i) {
    const float *x = rows + (i % rowCount) * n;
    samples[i] = runner.scoreStandardised(x).inferenceUs;
  }
  t.firstUs = samples[0];
  // Insertion sort is enough for a few hundred values.
  for (int i = 1; i < runs; ++i) {
    const uint32_t v = samples[i];
    int j = i - 1;
    while (j >= 0 && samples[j] > v) {
      samples[j + 1] = samples[j];
      --j;
    }
    samples[j + 1] = v;
  }
  t.minUs = samples[0];
  t.medianUs = samples[runs / 2];
  t.maxUs = samples[runs - 1];
  return t;
}

void printParity(const char *label, const ParityResult &r) {
  Serial.printf(
      "Parity %s: %u/%u decisions, %u/%u outputs "
      "identical, largest step %d, score gap %.4f: %s\n",
      label, static_cast<unsigned>(r.decisionsMatched),
      static_cast<unsigned>(r.count),
      static_cast<unsigned>(r.identicalOutputs),
      static_cast<unsigned>(r.totalOutputs), r.largestStep,
      r.largestScoreGap, r.pass ? "PASS" : "FAIL");
}
