#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

#include "model_runner.h"

// How the firmware prepares features. The faults reproduce two
// common integration mistakes for the fault catalogue.
enum class FeatureFault : uint8_t {
  None,
  SwappedOrder,  // two features fed in the wrong positions
  SkippedStandardising,  // raw features fed straight to the
                         // model
};

struct ParityResult {
  size_t count = 0;
  size_t decisionsMatched = 0;
  size_t identicalOutputs = 0;
  size_t totalOutputs = 0;
  int largestStep = 0;
  float largestScoreGap = 0.0f;
  bool pass = false;
};

// Largest INT8 output difference accepted: one rounding step in
// each of the four layers of the book's autoencoders.
constexpr int PARITY_MAX_STEP = 4;

// Runs a parity set through the device and compares the outputs
// and decisions with Python's. `threshold` is the threshold the
// firmware uses; `referenceThreshold` is the one Python used.
template <typename Parity>
ParityResult checkParity(
    ModelRunner &runner, float threshold,
    float referenceThreshold,
    FeatureFault fault = FeatureFault::None) {
  ParityResult r;
  r.count = Parity::COUNT;
  for (size_t i = 0; i < Parity::COUNT; ++i) {
    float raw[Parity::FEATURES];
    for (size_t k = 0; k < Parity::FEATURES; ++k) {
      raw[k] = Parity::RAW_FEATURES[i][k];
    }
    ModelOutput out;
    if (fault == FeatureFault::SwappedOrder) {
      const float t = raw[0];
      raw[0] = raw[5];
      raw[5] = t;
    }
    out = fault == FeatureFault::SkippedStandardising
              ? runner.scoreStandardised(raw)
              : runner.score(raw);
    for (size_t k = 0; k < Parity::OUTPUTS; ++k) {
      const int step =
          abs(runner.rawOutput(k) - Parity::INT8_OUTPUT[i][k]);
      if (step == 0) ++r.identicalOutputs;
      if (step > r.largestStep) r.largestStep = step;
      ++r.totalOutputs;
    }
    r.largestScoreGap = fmaxf(
        r.largestScoreGap, fabsf(out.score - Parity::SCORE[i]));
    if ((out.score > threshold) ==
        (Parity::SCORE[i] > referenceThreshold)) {
      ++r.decisionsMatched;
    }
  }
  r.pass = r.decisionsMatched == r.count &&
           r.largestStep <= PARITY_MAX_STEP;
  return r;
}

struct TimingStats {
  uint32_t firstUs = 0;
  uint32_t minUs = 0;
  uint32_t medianUs = 0;
  uint32_t maxUs = 0;
};

// Smallest arena, to 16 bytes, in which begin() succeeds.
size_t minimumArena(const ModelManifest &manifest,
                    const tflite::MicroOpResolver &resolver,
                    uint8_t *arena, size_t maxBytes);

// Times `runs` inferences on the given standardised rows; the
// first inference after begin() is reported separately.
TimingStats measureInference(ModelRunner &runner,
                             const float *rows, size_t rowCount,
                             int runs);

void printParity(const char *label, const ParityResult &r);
