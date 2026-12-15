#include "detectors.h"

#include <math.h>

#include "decision_tree.h"
#include "detector_params.h"

bool RangeDetector::flag(const FeatureVector &f) const {
  using namespace DetectorParams;
  const float t = f.values[T_MEAN];
  const float rh = f.values[RH_MEAN];
  return t < T_MEAN_MIN || t > T_MEAN_MAX || rh < RH_MEAN_MIN ||
         rh > RH_MEAN_MAX;
}

float ZScoreDetector::score(const FeatureVector &f) {
  using namespace DetectorParams;
  const float x[2] = {f.values[T_MEAN], f.values[RH_MEAN]};
  if (seen_ == 0) {
    mean_[0] = x[0];
    mean_[1] = x[1];
    var_[0] = Z_INITIAL_VAR_T;
    var_[1] = Z_INITIAL_VAR_RH;
  }
  float z = 0.0f;
  if (seen_ >= Z_WARMUP_WINDOWS) {
    for (int i = 0; i < 2; ++i) {
      z = fmaxf(z, fabsf(x[i] - mean_[i]) / sqrtf(var_[i]));
    }
  }
  for (int i = 0; i < 2; ++i) {
    const float delta = x[i] - mean_[i];
    mean_[i] += Z_ALPHA * delta;
    var_[i] =
        (1.0f - Z_ALPHA) * (var_[i] + Z_ALPHA * delta * delta);
  }
  if (seen_ < 0xFFFF) ++seen_;
  return z;
}

bool ZScoreDetector::flag(float z) const {
  return z > DetectorParams::Z_THRESHOLD;
}

void standardise(const FeatureVector &f, float *out) {
  for (uint8_t i = 0; i < FeatureVector::SIZE; ++i) {
    out[i] = (f.values[i] - DetectorParams::FEATURE_MEAN[i]) /
             DetectorParams::FEATURE_SCALE[i];
  }
}

bool treeFlag(const float *standardised) {
  return DecisionTree::predict(standardised);
}

bool Confirmation::update(bool flagged) {
  run_ = flagged ? (run_ < 255 ? run_ + 1 : run_) : 0;
  return run_ >= needed_;
}
