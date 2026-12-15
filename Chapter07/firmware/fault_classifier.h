#pragma once

#include <stddef.h>
#include <stdint.h>

#include "detection_decision.h"
#include "window_features.h"

struct ClassifierOutput {
  ClassifierResult result;
  float probabilities[3] = {};
  uint32_t inferenceUs = 0;
};

// Runs the INT8 normal / sensor fault / environmental anomaly classifier.
class FaultClassifier {
 public:
  bool begin();
  ClassifierOutput run(const WindowFeatureVector &features);

 private:
  static constexpr size_t TENSOR_ARENA_SIZE = 8192;
  alignas(16) uint8_t tensorArena_[TENSOR_ARENA_SIZE];
  bool ready_ = false;
};
