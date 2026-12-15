#include "vibration_features.h"

#include <math.h>

namespace {

constexpr float TWO_PI = 6.28318531f;
constexpr size_t N = VibrationConfig::WINDOW_SAMPLES;

float safeLog(float value) {
  return logf(value > VibrationConfig::LOG_FLOOR ? value
                                                 : VibrationConfig::LOG_FLOOR);
}

float hannWeight(size_t index) {
  return 0.5f - 0.5f * cosf(TWO_PI * static_cast<float>(index) /
                            static_cast<float>(N - 1));
}

const char *const kFeatureNames[VibrationConfig::FEATURE_COUNT] = {
    "x RMS",       "y RMS",       "z RMS",       "x 1x amplitude",
    "y 1x amplitude", "z 1x amplitude", "x 2x amplitude", "y 2x amplitude",
    "z 2x amplitude", "x kurtosis",  "y kurtosis",  "z kurtosis",
    "x high-frequency RMS", "y high-frequency RMS", "z high-frequency RMS",
    "y 0.5x amplitude"};

}  // namespace

const char *featureName(size_t index) {
  return index < VibrationConfig::FEATURE_COUNT ? kFeatureNames[index] : "?";
}

void StreamingFeatures::Goertzel::tune(float frequencyHz) {
  coeff = 2.0f * cosf(TWO_PI * frequencyHz / VibrationConfig::SAMPLE_RATE_HZ);
  s1 = 0.0f;
  s2 = 0.0f;
}

void StreamingFeatures::Goertzel::push(float value) {
  const float s0 = value + coeff * s1 - s2;
  s2 = s1;
  s1 = s0;
}

float StreamingFeatures::Goertzel::amplitude(float windowSum) const {
  const float power = s1 * s1 + s2 * s2 - coeff * s1 * s2;
  // Dividing by the sum of the window weights gives the sine amplitude.
  return 2.0f * sqrtf(power > 0.0f ? power : 0.0f) / windowSum;
}

void StreamingFeatures::begin(float shaftSpeedHz) {
  for (Axis &axis : axes_) {
    axis = Axis{};
    axis.order1.tune(shaftSpeedHz);
    axis.order2.tune(2.0f * shaftSpeedHz);
  }
  halfOrderY_.tune(0.5f * shaftSpeedHz);
  hannSum_ = 0.0f;
  count_ = 0;
}

void StreamingFeatures::addAxis(Axis &axis, float value,
                                float hann) {
  const float v2 = value * value;
  axis.sum1 += value;
  axis.sum2 += v2;
  axis.sum3 += v2 * value;
  axis.sum4 += v2 * v2;
  if (count_ > 0) {
    const float d = value - axis.previous;
    axis.diffSq += d * d;
  }
  axis.previous = value;
  axis.order1.push(hann * value);
  axis.order2.push(hann * value);
}

void StreamingFeatures::add(const VibrationSample &sample) {
  if (complete()) return;
  const float hann = hannWeight(count_);
  addAxis(axes_[0], sample.x, hann);
  addAxis(axes_[1], sample.y, hann);
  addAxis(axes_[2], sample.z, hann);
  halfOrderY_.push(hann * sample.y);
  hannSum_ += hann;
  ++count_;
}

FeatureVector StreamingFeatures::compute() const {
  FeatureVector f;
  const float n = static_cast<float>(count_ > 0 ? count_ : 1);
  for (size_t a = 0; a < VibrationConfig::AXES; ++a) {
    const Axis &axis = axes_[a];
    // Central moments from the running sums.
    const float mean = axis.sum1 / n;
    const float m2 = axis.sum2 / n - mean * mean;
    const float m4 = axis.sum4 / n - 4.0f * mean * axis.sum3 / n +
                     6.0f * mean * mean * axis.sum2 / n -
                     3.0f * mean * mean * mean * mean;
    const float variance = m2 > 1e-12f ? m2 : 1e-12f;
    const float kurtosis = m4 / (variance * variance);
    const float hfRms = sqrtf(axis.diffSq / (n > 1.0f ? n - 1.0f : 1.0f));

    f.values[0 + a] = safeLog(sqrtf(variance));
    f.values[3 + a] = safeLog(axis.order1.amplitude(hannSum_));
    f.values[6 + a] = safeLog(axis.order2.amplitude(hannSum_));
    f.values[9 + a] = safeLog(kurtosis);
    f.values[12 + a] = safeLog(hfRms);
  }
  f.values[15] = safeLog(halfOrderY_.amplitude(hannSum_));
  return f;
}

FeatureVector computeBufferedFeatures(const VibrationSample *window,
                                      size_t count, float shaftSpeedHz) {
  // Straightforward two-pass computation over a stored window.
  FeatureVector f;
  const float n = static_cast<float>(count);
  for (size_t a = 0; a < VibrationConfig::AXES; ++a) {
    auto value = [&](size_t i) {
      return a == 0 ? window[i].x : (a == 1 ? window[i].y : window[i].z);
    };
    double mean = 0.0;
    for (size_t i = 0; i < count; ++i) mean += value(i);
    mean /= n;
    double m2 = 0.0, m4 = 0.0, diffSq = 0.0;
    double re1 = 0.0, im1 = 0.0, re2 = 0.0, im2 = 0.0, reH = 0.0, imH = 0.0;
    double hannSum = 0.0;
    for (size_t i = 0; i < count; ++i) {
      const double d = value(i) - mean;
      m2 += d * d;
      m4 += d * d * d * d;
      if (i > 0) {
        const double step = value(i) - value(i - 1);
        diffSq += step * step;
      }
      const double w = 0.5 - 0.5 * cos(TWO_PI * i / (n - 1.0));
      hannSum += w;
      const double t = i / static_cast<double>(VibrationConfig::SAMPLE_RATE_HZ);
      re1 += w * value(i) * cos(TWO_PI * shaftSpeedHz * t);
      im1 += w * value(i) * sin(TWO_PI * shaftSpeedHz * t);
      re2 += w * value(i) * cos(TWO_PI * 2.0 * shaftSpeedHz * t);
      im2 += w * value(i) * sin(TWO_PI * 2.0 * shaftSpeedHz * t);
      if (a == 1) {
        reH += w * value(i) * cos(TWO_PI * 0.5 * shaftSpeedHz * t);
        imH += w * value(i) * sin(TWO_PI * 0.5 * shaftSpeedHz * t);
      }
    }
    m2 /= n;
    m4 /= n;
    f.values[0 + a] = safeLog(static_cast<float>(sqrt(m2)));
    f.values[3 + a] = safeLog(static_cast<float>(2.0 * sqrt(re1 * re1 + im1 * im1) / hannSum));
    f.values[6 + a] = safeLog(static_cast<float>(2.0 * sqrt(re2 * re2 + im2 * im2) / hannSum));
    f.values[9 + a] = safeLog(static_cast<float>(m4 / (m2 * m2)));
    f.values[12 + a] = safeLog(static_cast<float>(sqrt(diffSq / (n - 1.0))));
    if (a == 1) {
      f.values[15] = safeLog(static_cast<float>(2.0 * sqrt(reH * reH + imH * imH) / hannSum));
    }
  }
  return f;
}
