#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model_manifest.h"

namespace tflite {
class MicroOpResolver;
}

// Why a model could not be started.
enum class RunnerStatus : uint8_t {
  Ok = 0,
  ChecksumMismatch,  // bytes differ from the manifest
  SchemaMismatch,    // model built for another schema version
  MissingOperator,  // resolver lacks an operator the model uses
  ArenaTooSmall,    // tensors do not fit in the arena
  InterfaceMismatch,  // input or output shape or type differs
  QuantisationMismatch,  // scale or zero point differs from
                         // manifest
};

const char *statusName(RunnerStatus status);

struct ModelOutput {
  bool valid = false;
  float score = 0.0f;  // mean squared reconstruction error
  uint32_t inferenceUs = 0;
};

// Runs one TensorFlow Lite Micro model described by a manifest.
// begin() checks the deployment before any inference runs.
class ModelRunner {
 public:
  ModelRunner() = default;
  ~ModelRunner() { end(); }
  ModelRunner(const ModelRunner &) = delete;
  ModelRunner &operator=(const ModelRunner &) = delete;

  RunnerStatus begin(const ModelManifest &manifest,
                     const tflite::MicroOpResolver &resolver,
                     uint8_t *arena, size_t arenaBytes);
  void end();
  bool ready() const { return interpreter_ != nullptr; }

  // Standardises the raw features with the manifest's scaler,
  // runs the model, and returns the reconstruction error.
  ModelOutput score(const float *rawFeatures);
  // The same with features that are already standardised.
  ModelOutput scoreStandardised(const float *x);

  int8_t rawOutput(size_t index) const;
  size_t arenaUsedBytes() const;
  const char *missingOperator() const { return missingOp_; }
  const ModelManifest &manifest() const { return manifest_; }

 private:
  ModelManifest manifest_{};
  void *interpreter_ = nullptr;
  const char *missingOp_ = "";
};
