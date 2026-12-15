#pragma once

#include <stddef.h>
#include <stdint.h>

#include "vibration_config.h"
#include "vibration_features.h"

// Describes one TensorFlow Lite model stored in flash.
struct ModelSpec {
  const char *name;
  const unsigned char *data;
  size_t length;
  bool int8;                 // full-integer model with INT8 input and output
  float inputScale;          // INT8 quantisation parameters (unused for float)
  int32_t inputZeroPoint;
  float outputScale;
  int32_t outputZeroPoint;
};

struct ScoreResult {
  bool valid = false;
  float score = 0.0f;              // mean squared reconstruction error
  size_t largestResidual = 0;      // feature with the largest squared error
  uint32_t inferenceUs = 0;
};

// Runs an autoencoder with TensorFlow Lite Micro and turns its
// reconstruction into an anomaly score.
class AutoencoderRunner {
 public:
  AutoencoderRunner() = default;
  ~AutoencoderRunner();
  AutoencoderRunner(const AutoencoderRunner &) = delete;
  AutoencoderRunner &operator=(const AutoencoderRunner &) = delete;

  // The tensor arena is supplied by the caller so it can be sized and
  // shared deliberately.
  bool begin(const ModelSpec &spec, uint8_t *arena, size_t arenaSize);

  // `standardised` holds the features after (value - mean) / scale.
  ScoreResult score(const float *standardised);

  size_t arenaUsedBytes() const;

  // Raw INT8 reconstruction from the most recent score() call.
  int8_t rawOutput(size_t index) const;
  const ModelSpec &spec() const { return spec_; }

 private:
  ModelSpec spec_{};
  void *interpreter_ = nullptr;
  bool ready_ = false;
};

// Applies the training-set standardisation to a feature vector.
void standardise(const FeatureVector &features, const float *mean,
                 const float *scale, float *out);
