#include <cstdio>
#include <cstdlib>

#include "detector_params.h"
#include "detectors.h"
#include "parity_vectors.h"

namespace {
int failures = 0;

void expect(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

FeatureVector climate(float t, float rh) {
  FeatureVector f;
  f.values[T_MEAN] = t;
  f.values[RH_MEAN] = rh;
  return f;
}
}  // namespace

int main() {
  using namespace DetectorParams;
  RangeDetector range;
  expect(!range.flag(climate(20.0f, 60.0f)),
         "normal climate ok");
  expect(range.flag(climate(T_MEAN_MAX + 0.1f, 60.0f)),
         "temperature above the range flagged");
  expect(range.flag(climate(20.0f, RH_MEAN_MIN - 0.1f)),
         "humidity below the range flagged");

  ZScoreDetector z;
  float score = 0.0f;
  for (int i = 0; i < Z_WARMUP_WINDOWS; ++i) {
    score += z.score(climate(20.0f, 60.0f));
  }
  expect(score == 0.0f, "no z-score during warm-up");
  expect(!z.flag(z.score(climate(20.0f, 60.0f))),
         "steady climate not flagged");
  expect(z.flag(z.score(climate(24.0f, 60.0f))),
         "sudden 4 C jump flagged");

  Confirmation confirm(2);
  const bool a = confirm.update(true);
  const bool b = confirm.update(true);
  const bool c = confirm.update(false);
  expect(!a && b && !c, "two consecutive flags confirm");

  // The generated tree must reproduce scikit-learn's decisions.
  int same = 0;
  for (size_t i = 0; i < Parity::COUNT; ++i) {
    FeatureVector f;
    for (int k = 0; k < FeatureVector::SIZE; ++k) {
      f.values[k] = Parity::RAW_FEATURES[i][k];
    }
    float x[FeatureVector::SIZE];
    standardise(f, x);
    if (treeFlag(x) == Parity::TREE_FLAG[i]) ++same;
  }
  expect(same == static_cast<int>(Parity::COUNT),
         "tree matches scikit-learn on parity windows");

  std::printf(failures ? "FAILED\n" : "ALL PASSED\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
