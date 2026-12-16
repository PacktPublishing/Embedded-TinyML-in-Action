#pragma once

#include <math.h>
#include <stdint.h>

// Small deterministic generator so the firmware simulation and
// the host-side dataset generator produce identical sequences
// for a seed.
class SimRandom {
 public:
  explicit SimRandom(uint32_t seed = 1u)
      : state_(seed ? seed : 1u) {}

  uint32_t next() {
    uint32_t x = state_;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state_ = x;
    return x;
  }

  // Uniform value in [0, 1).
  float uniform() {
    return (next() >> 8) * (1.0f / 16777216.0f);
  }

  float uniform(float low, float high) {
    return low + (high - low) * uniform();
  }

  // Approximately normal value (sum of uniforms).
  float normal(float mean, float stddev) {
    float sum = 0.0f;
    for (int i = 0; i < 6; ++i) sum += uniform();
    return mean + stddev * (sum - 3.0f) * 1.41421356f;
  }

 private:
  uint32_t state_;
};
