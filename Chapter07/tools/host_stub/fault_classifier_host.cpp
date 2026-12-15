// Desktop replacement for fault_classifier.cpp: same interface, float weights.
#include "../../firmware/fault_classifier.h"

#include <cstdlib>

#include "../float_mlp.h"

namespace {
FloatMlp gMlp;
}

bool FaultClassifier::begin() {
  const char *path = std::getenv("FLOAT_MODEL");
  gMlp.load(path ? path : "model/float_model.txt");
  ready_ = true;
  return true;
}

ClassifierOutput FaultClassifier::run(const WindowFeatureVector &features) {
  ClassifierOutput out;
  const std::vector<float> p = gMlp.predict(features.values);
  size_t best = 0;
  for (size_t i = 0; i < 3; ++i) {
    out.probabilities[i] = p[i];
    if (p[i] > p[best]) best = i;
  }
  out.result.valid = true;
  out.result.condition = static_cast<Condition>(best);
  out.result.confidence = p[best];
  return out;
}
