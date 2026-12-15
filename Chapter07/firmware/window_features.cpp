#include "window_features.h"

#include <math.h>

namespace {

struct Stats {
  float mean = 0.0f;
  float stddev = 0.0f;
  size_t n = 0;
};

Stats statsOf(const float *v, const bool *valid, size_t count) {
  Stats s;
  double sum = 0.0;
  for (size_t i = 0; i < count; ++i) {
    if (valid[i]) {
      sum += v[i];
      ++s.n;
    }
  }
  if (s.n == 0) return s;
  s.mean = static_cast<float>(sum / s.n);
  double sq = 0.0;
  for (size_t i = 0; i < count; ++i) {
    if (valid[i]) {
      const double d = v[i] - s.mean;
      sq += d * d;
    }
  }
  s.stddev = static_cast<float>(sqrt(sq / s.n));
  return s;
}

float maxStep(const float *v, const bool *valid, size_t count) {
  float best = 0.0f;
  bool have = false;
  float last = 0.0f;
  for (size_t i = 0; i < count; ++i) {
    if (!valid[i]) continue;
    if (have) {
      const float step = fabsf(v[i] - last);
      if (step > best) best = step;
    }
    last = v[i];
    have = true;
  }
  return best;
}

}  // namespace

void WindowFeatures::reset() { count_ = 0; }

void WindowFeatures::add(float readingA, bool validA, float readingB,
                         bool validB) {
  if (count_ >= MonitorConfig::WINDOW_SAMPLES) return;
  a_[count_] = readingA;
  b_[count_] = readingB;
  validA_[count_] = validA;
  validB_[count_] = validB;
  ++count_;
}

WindowFeatureVector WindowFeatures::compute(float commissionedOffsetC) const {
  WindowFeatureVector out;
  const size_t n = count_;
  if (n == 0) return out;

  // 0: invalid fraction across both probes.
  size_t invalid = 0;
  for (size_t i = 0; i < n; ++i) {
    if (!validA_[i]) ++invalid;
    if (!validB_[i]) ++invalid;
  }
  out.values[0] = static_cast<float>(invalid) / static_cast<float>(2 * n);

  // 1-2: disagreement between the probes on paired samples.
  double dSum = 0.0, dSq = 0.0;
  size_t paired = 0;
  for (size_t i = 0; i < n; ++i) {
    if (validA_[i] && validB_[i]) {
      const double d = a_[i] - b_[i];
      dSum += d;
      dSq += d * d;
      ++paired;
    }
  }
  if (paired > 0) {
    const double mean = dSum / paired;
    const double var = dSq / paired - mean * mean;
    out.rawMeanDifferenceC = static_cast<float>(mean);
    out.values[1] =
        fabsf(static_cast<float>(mean) - commissionedOffsetC);
    out.values[2] =
        static_cast<float>(sqrt(var > 0.0 ? var : 0.0));
    out.pairedDataAvailable = true;
  }

  // 3 and 6: trend and level of the probe average (B corrected by the offset).
  double sx = 0.0, sy = 0.0, sxx = 0.0, sxy = 0.0;
  size_t m = 0;
  for (size_t i = 0; i < n; ++i) {
    float y;
    if (validA_[i] && validB_[i]) {
      y = 0.5f * (a_[i] + (b_[i] - commissionedOffsetC));
    } else if (validA_[i]) {
      y = a_[i];
    } else if (validB_[i]) {
      y = b_[i] - commissionedOffsetC;
    } else {
      continue;
    }
    const double x = static_cast<double>(i);
    sx += x;
    sy += y;
    sxx += x * x;
    sxy += x * y;
    ++m;
  }
  if (m >= 2) {
    const double denom = m * sxx - sx * sx;
    const double slope = denom != 0.0 ? (m * sxy - sx * sy) / denom : 0.0;
    out.values[3] = static_cast<float>(slope * n);
    out.values[6] = static_cast<float>(sy / m) - MonitorConfig::SETPOINT_C;
  }

  // 4: largest step on either probe.
  const float stepA = maxStep(a_, validA_, n);
  const float stepB = maxStep(b_, validB_, n);
  out.values[4] = stepA > stepB ? stepA : stepB;

  // 5: activity ratio. A stuck probe drives this towards zero.
  const Stats sa = statsOf(a_, validA_, n);
  const Stats sb = statsOf(b_, validB_, n);
  const float hi = sa.stddev > sb.stddev ? sa.stddev : sb.stddev;
  const float lo = sa.stddev > sb.stddev ? sb.stddev : sa.stddev;
  if (sa.n == 0 || sb.n == 0) {
    out.values[5] = 0.0f;
  } else {
    out.values[5] = hi > 1e-4f ? lo / hi : 1.0f;
  }

  return out;
}
