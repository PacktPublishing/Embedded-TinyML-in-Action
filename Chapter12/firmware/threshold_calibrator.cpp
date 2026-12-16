#include "threshold_calibrator.h"

#include <math.h>

namespace {

// The 99.5th percentile, as in Chapter 5, and the range taken
// between the 0.1th and 99.9th percentiles plus a margin.
constexpr float SCORE_Q = 99.5f;
constexpr float LOW_Q = 0.1f, HIGH_Q = 99.9f;
constexpr float T_MARGIN = 1.0f, RH_MARGIN = 3.0f;

uint16_t binOf(float v, float lo, float width, uint16_t bins) {
  float k = floorf((v - lo) / width);
  if (!(k >= 0.0f)) k = 0.0f;  // also catches NaN
  if (k > bins - 1) k = bins - 1;
  return static_cast<uint16_t>(k);
}

void bump(uint16_t &count) {
  if (count < 0xFFFF) ++count;
}

// Index of the bin holding the q-th percentile of counts summed
// over the completed weeks.
template <uint16_t N>
int16_t quantileBin(const uint16_t (*weeks)[N], uint8_t current,
                    uint8_t filled, uint8_t total, float q) {
  uint32_t sum[N] = {};
  uint32_t all = 0;
  for (uint8_t back = 1; back <= filled; ++back) {
    const uint8_t w = (current + total - back) % total;
    for (uint16_t i = 0; i < N; ++i) {
      sum[i] += weeks[w][i];
      all += weeks[w][i];
    }
  }
  if (all == 0) return -1;
  const float target = q / 100.0f * static_cast<float>(all);
  uint32_t running = 0;
  for (uint16_t i = 0; i < N; ++i) {
    running += sum[i];
    if (static_cast<float>(running) >= target) return i;
  }
  return N - 1;
}

}  // namespace

void ThresholdCalibrator::add(float score, float tMean,
                              float rhMean) {
  const uint8_t w = h_.current;
  const float logScore = score > 0.0f ? log10f(score) : -9.0f;
  bump(h_.score[w][binOf(logScore, -3.0f, 4.0f / SCORE_BINS,
                         SCORE_BINS)]);
  bump(h_.t[w][binOf(tMean, 0.0f, 0.5f, T_BINS)]);
  bump(h_.rh[w][binOf(rhMean, 0.0f, 1.0f, RH_BINS)]);
}

bool ThresholdCalibrator::endWeek(DetectionSettings &out) {
  // The current week is complete: count it with the weeks kept.
  if (h_.weeksFilled < WEEKS) ++h_.weeksFilled;
  const uint8_t c = (h_.current + 1) % WEEKS;  // one past it
  const uint8_t filled = h_.weeksFilled, n = WEEKS;
  const int16_t s =
      quantileBin<SCORE_BINS>(h_.score, c, filled, n, SCORE_Q);
  const int16_t tLo =
      quantileBin<T_BINS>(h_.t, c, filled, n, LOW_Q);
  const int16_t tHi =
      quantileBin<T_BINS>(h_.t, c, filled, n, HIGH_Q);
  const int16_t rLo =
      quantileBin<RH_BINS>(h_.rh, c, filled, n, LOW_Q);
  const int16_t rHi =
      quantileBin<RH_BINS>(h_.rh, c, filled, n, HIGH_Q);

  // Start the next week in place of the oldest.
  h_.current = c;
  for (auto &k : h_.score[c]) k = 0;
  for (auto &k : h_.t[c]) k = 0;
  for (auto &k : h_.rh[c]) k = 0;
  if (h_.weeksFilled == WEEKS) h_.weeksFilled = WEEKS - 1;
  if (s < 0) return false;

  // Upper bin edges for high quantiles, lower for low ones.
  DetectionSettings r;
  r.aeThreshold =
      powf(10.0f, -3.0f + 4.0f * (s + 1) / SCORE_BINS);
  r.tMin = 0.5f * tLo - T_MARGIN;
  r.tMax = 0.5f * (tHi + 1) + T_MARGIN;
  r.rhMin = 1.0f * rLo - RH_MARGIN;
  r.rhMax = 1.0f * (rHi + 1) + RH_MARGIN;
  out = clampToEnvelope(r);
  return true;
}
