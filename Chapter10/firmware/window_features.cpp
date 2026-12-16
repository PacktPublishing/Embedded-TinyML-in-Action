#include "window_features.h"

#include <math.h>

namespace {

constexpr float PI_F = 3.14159265f;
constexpr float SAMPLES_PER_HOUR =
    3600.0f / PipelineConfig::SAMPLE_SECONDS;

void timeOfDay(float hourOfDay, float *out) {
  const float angle = 2.0f * PI_F * hourOfDay / 24.0f;
  out[HOUR_SIN] = sinf(angle);
  out[HOUR_COS] = cosf(angle);
}

}  // namespace

void WindowFeatureExtractor::addChannel(ChannelSums &s,
                                        int16_t *ring,
                                        int16_t value) {
  const int32_t v = value;
  if (count_ < N) {
    // Window still filling: the new sample takes the next slot.
    s.sumIndexed += static_cast<int32_t>(count_) * v;
    s.sum += v;
    s.sumSquares += v * v;
    ring[(head_ + count_) % N] = value;
    return;
  }
  // Full window: drop the oldest sample, shift every position
  // down by one, and add the new sample at position N - 1.
  const int32_t old = ring[head_];
  s.sumIndexed -= s.sum - old;
  s.sumIndexed += static_cast<int32_t>(N - 1) * v;
  s.sum += v - old;
  s.sumSquares += v * v - old * old;
  ring[head_] = value;
}

bool WindowFeatureExtractor::push(const CleanSample &sample) {
  addChannel(tSums_, temperature_, sample.temperatureDeci);
  addChannel(rhSums_, humidity_, sample.humidityDeci);

  const uint8_t slot =
      (count_ < N) ? (head_ + count_) % N : head_;
  if (count_ == N) heldCount_ -= held_[slot];
  held_[slot] = sample.held ? 1 : 0;
  heldCount_ += held_[slot];

  if (count_ < N) {
    ++count_;
    // The first window is ready as soon as it has filled.
    return count_ == N;
  }
  head_ = (head_ + 1) % N;
  if (++sinceReady_ < PipelineConfig::HOP_SAMPLES) return false;
  sinceReady_ = 0;
  return true;
}

void WindowFeatureExtractor::channelFeatures(
    const ChannelSums &s, const int16_t *ring,
    float *out) const {
  const float n = static_cast<float>(count_);
  const float mean = s.sum / n;
  // Exact integer arithmetic until the final division.
  const int64_t spread =
      static_cast<int64_t>(count_) * s.sumSquares -
      static_cast<int64_t>(s.sum) * s.sum;
  const float variance = spread / (n * n);

  const int32_t sx = count_ * (count_ - 1) / 2;
  const int32_t sxx =
      (count_ - 1) * count_ * (2 * count_ - 1) / 6;
  const int64_t slopeNum =
      static_cast<int64_t>(count_) * s.sumIndexed -
      static_cast<int64_t>(sx) * s.sum;
  const int64_t slopeDen = static_cast<int64_t>(count_) * sxx -
                           static_cast<int64_t>(sx) * sx;

  int16_t lo = ring[0];
  int16_t hi = ring[0];
  for (uint8_t i = 1; i < count_; ++i) {
    if (ring[i] < lo) lo = ring[i];
    if (ring[i] > hi) hi = ring[i];
  }

  out[0] = mean / 10.0f;
  out[1] = sqrtf(variance) / 10.0f;
  out[2] = lo / 10.0f;
  out[3] = hi / 10.0f;
  // Tenths per sample converted to units per hour.
  out[4] = static_cast<float>(slopeNum) / slopeDen / 10.0f *
           SAMPLES_PER_HOUR;
}

void WindowFeatureExtractor::features(
    float hourOfDay, FeatureVector &out) const {
  channelFeatures(tSums_, temperature_, &out.values[T_MEAN]);
  channelFeatures(rhSums_, humidity_, &out.values[RH_MEAN]);
  out.values[HELD_FRACTION] =
      static_cast<float>(heldCount_) / count_;
  timeOfDay(hourOfDay, out.values);
}

void WindowFeatureExtractor::recompute(
    float hourOfDay, FeatureVector &out) const {
  const int16_t *rings[2] = {temperature_, humidity_};
  for (uint8_t c = 0; c < 2; ++c) {
    double sum = 0.0;
    double sumIndexed = 0.0;
    float lo = 1e9f;
    float hi = -1e9f;
    for (uint8_t i = 0; i < count_; ++i) {
      const float v = rings[c][(head_ + i) % N] / 10.0f;
      sum += v;
      sumIndexed += i * v;
      if (v < lo) lo = v;
      if (v > hi) hi = v;
    }
    const double mean = sum / count_;
    double squares = 0.0;
    for (uint8_t i = 0; i < count_; ++i) {
      const double d = rings[c][(head_ + i) % N] / 10.0 - mean;
      squares += d * d;
    }
    const double xMean = (count_ - 1) / 2.0;
    double sxy = 0.0;
    double sxx = 0.0;
    for (uint8_t i = 0; i < count_; ++i) {
      const double v = rings[c][(head_ + i) % N] / 10.0;
      sxy += (i - xMean) * (v - mean);
      sxx += (i - xMean) * (i - xMean);
    }
    float *dst = &out.values[c == 0 ? T_MEAN : RH_MEAN];
    dst[0] = static_cast<float>(mean);
    dst[1] = static_cast<float>(sqrt(squares / count_));
    dst[2] = lo;
    dst[3] = hi;
    dst[4] = static_cast<float>(sxy / sxx * SAMPLES_PER_HOUR);
  }
  uint8_t heldTotal = 0;
  for (uint8_t i = 0; i < count_; ++i) heldTotal += held_[i];
  out.values[HELD_FRACTION] =
      static_cast<float>(heldTotal) / count_;
  timeOfDay(hourOfDay, out.values);
}
