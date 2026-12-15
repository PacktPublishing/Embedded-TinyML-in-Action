// Checks that ModelRunner::begin() reports each deployment
// problem with its own status, and that a correct deployment
// passes parity.
#include <cstdio>
#include <cstdlib>

#include "Arduino.h"
#include "classifier_manifest.h"
#include "deployment_checks.h"
#include "greenhouse_manifest.h"
#include "greenhouse_parity.h"
#include "model_runner.h"
#include "per_channel_manifest.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"

namespace host {
uint32_t nowMs = 0;
int pins[64] = {};
}  // namespace host
HostSerial Serial;
HostEsp ESP;
extern "C" void DebugLog(const char *) {}

namespace {
int failures = 0;
void expect(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}
alignas(16) uint8_t arena[8192];
}  // namespace

int main() {
  const unsigned char text[] = "123456789";
  expect(crc32(text, 9) == 0xCBF43926u, "CRC-32 check value");

  tflite::MicroMutableOpResolver<1> fc;
  fc.AddFullyConnected();
  ModelRunner r;
  const ModelManifest &gm = GreenhouseManifest::MANIFEST;

  expect(
      r.begin(gm, fc, arena, sizeof(arena)) == RunnerStatus::Ok,
      "greenhouse model starts");
  const ParityResult p = checkParity<GreenhouseParity>(
      r, gm.threshold, gm.threshold);
  expect(p.pass, "greenhouse parity passes");

  expect(
      r.begin(ClassifierManifest::MANIFEST, fc, arena,
              sizeof(arena)) == RunnerStatus::MissingOperator,
      "missing Softmax reported");

  ModelManifest stale = gm;
  stale.data = PerChannelData::BYTES;
  stale.length = PerChannelData::LENGTH;
  expect(r.begin(stale, fc, arena, sizeof(arena)) ==
             RunnerStatus::ChecksumMismatch,
         "stale bytes reported");

  ModelManifest typed = gm;
  typed.outputScale = 0.0668f;
  expect(r.begin(typed, fc, arena, sizeof(arena)) ==
             RunnerStatus::QuantisationMismatch,
         "wrong output scale reported");

  expect(r.begin(gm, fc, arena, 512) ==
             RunnerStatus::ArenaTooSmall,
         "small arena reported");

  std::printf(failures ? "FAILED\n" : "ALL PASSED\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
