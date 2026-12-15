#include "fault_catalogue.h"

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include "classifier_manifest.h"
#include "config.h"
#include "deployment_checks.h"
#include "greenhouse_manifest.h"
#include "greenhouse_parity.h"
#include "model_runner.h"
#include "per_channel_manifest.h"
#include "per_channel_parity.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"

namespace {

// Python's threshold for the float32 version of the greenhouse
// model, as it would be copied by hand from a notebook.
constexpr float FLOAT32_THRESHOLD = 0.0221210290f;

void report(const char *fault, RunnerStatus status,
            const ParityResult *parity, const char *caughtBy) {
  Serial.printf("Fault: %s\n", fault);
  Serial.printf("  begin():  %s\n", statusName(status));
  if (parity != nullptr) {
    Serial.printf(
        "  parity:   %u/%u decisions, largest step %d: %s\n",
        static_cast<unsigned>(parity->decisionsMatched),
        static_cast<unsigned>(parity->count),
        parity->largestStep, parity->pass ? "PASS" : "FAIL");
  }
  Serial.printf("  caught by: %s\n", caughtBy);
}

}  // namespace

void runFaultCatalogue(uint8_t *arena, size_t arenaBytes) {
  static tflite::MicroMutableOpResolver<1> fcOnly;
  static tflite::MicroMutableOpResolver<2> fcSoftmax;
  static bool ready = false;
  if (!ready) {
    fcOnly.AddFullyConnected();
    fcSoftmax.AddFullyConnected();
    fcSoftmax.AddSoftmax();
    ready = true;
  }
  const ModelManifest &gm = GreenhouseManifest::MANIFEST;
  const float thr = gm.threshold;
  ModelRunner r;
  RunnerStatus s;

  Serial.println("\n=== Deployment fault catalogue ===");

  // 1. A model that needs an operator the resolver lacks.
  s = r.begin(ClassifierManifest::MANIFEST, fcOnly, arena,
              arenaBytes);
  report(
      "Chapter 7 classifier with a FullyConnected-only "
      "resolver",
      s, nullptr, "operator check in begin()");
  Serial.printf("  missing:  %s\n", r.missingOperator());
  s = r.begin(ClassifierManifest::MANIFEST, fcSoftmax, arena,
              arenaBytes);
  report("Same model after registering Softmax", s, nullptr,
         "nothing to catch");
  r.end();

  // 2. An arena far too small for the model. (One only slightly
  // too small can crash this runtime instead; see config.h.)
  s = r.begin(gm, fcOnly, arena, Config::TOO_SMALL_ARENA_BYTES);
  report("Arena of 512 bytes", s, nullptr,
         "allocation in begin()");

  // 3. New model bytes with the old manifest (stale header).
  ModelManifest stale = gm;
  stale.data = PerChannelData::BYTES;
  stale.length = PerChannelData::LENGTH;
  s = r.begin(stale, fcOnly, arena, arenaBytes);
  report("Model bytes regenerated without the manifest", s,
         nullptr, "checksum in begin()");

  // 4. Quantisation parameters typed in by hand.
  ModelManifest typed = gm;
  typed.outputScale = 0.0668f;
  s = r.begin(typed, fcOnly, arena, arenaBytes);
  report("Output scale typed as 0.0668", s, nullptr,
         "quantisation check in begin()");

  // 5. The converter's default per-channel weights.
  s = r.begin(PerChannelManifest::MANIFEST, fcOnly, arena,
              arenaBytes);
  ParityResult p = checkParity<PerChannelParity>(
      r, PerChannelManifest::MANIFEST.threshold,
      PerChannelManifest::MANIFEST.threshold);
  report("Per-channel INT8 weights (converter default)", s, &p,
         p.pass ? "not caught" : "parity check");

  // 6 to 8 use the correct model with integration mistakes.
  s = r.begin(gm, fcOnly, arena, arenaBytes);
  p = checkParity<GreenhouseParity>(r, thr, thr,
                                    FeatureFault::SwappedOrder);
  report("Temperature and humidity means swapped", s, &p,
         p.pass ? "not caught" : "parity check");

  p = checkParity<GreenhouseParity>(
      r, thr, thr, FeatureFault::SkippedStandardising);
  report("Standardisation skipped", s, &p,
         p.pass ? "not caught" : "parity check");

  p = checkParity<GreenhouseParity>(r, FLOAT32_THRESHOLD, thr);
  report("Threshold taken from the float32 model", s, &p,
         p.pass ? "not caught" : "parity check");
  r.end();
  Serial.println("=== End of catalogue ===");
}
