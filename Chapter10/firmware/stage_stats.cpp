#include "stage_stats.h"

#include <Arduino.h>

#include <algorithm>

uint32_t cycleCount() { return ESP.getCycleCount(); }

void StageStats::add(uint32_t cycles) {
  if (count_ < CAPACITY) samples_[count_++] = cycles;
}

void StageStats::finish() {
  std::sort(samples_, samples_ + count_);
}

uint32_t StageStats::minCycles() const {
  return count_ ? samples_[0] : 0;
}

uint32_t StageStats::medianCycles() const {
  return count_ ? samples_[count_ / 2] : 0;
}

uint32_t StageStats::maxCycles() const {
  return count_ ? samples_[count_ - 1] : 0;
}

void StageStats::print(const char *stage) const {
  const float mhz = static_cast<float>(getCpuFrequencyMhz());
  Serial.printf(
      "%-28s n=%4u  median %8lu cycles %9.1f us  "
      "min %9.1f  max %9.1f us\n",
      stage, static_cast<unsigned>(count_),
      static_cast<unsigned long>(medianCycles()),
      medianCycles() / mhz, minCycles() / mhz,
      maxCycles() / mhz);
}
