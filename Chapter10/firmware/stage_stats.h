#pragma once

#include <stddef.h>
#include <stdint.h>

// Collects the duration of repeated runs of one stage, in CPU
// cycles, and reports the minimum, median, and maximum.
class StageStats {
 public:
  static constexpr size_t CAPACITY = 1024;

  void clear() { count_ = 0; }
  void add(uint32_t cycles);
  size_t count() const { return count_; }

  // Sorts the samples; call once, after the last add().
  void finish();
  uint32_t minCycles() const;
  uint32_t medianCycles() const;
  uint32_t maxCycles() const;

  // Prints one line: cycles and microseconds at the current
  // CPU frequency.
  void print(const char *stage) const;

 private:
  uint32_t samples_[CAPACITY];
  size_t count_ = 0;
};

// Reads the Xtensa cycle counter, which counts every CPU clock.
uint32_t cycleCount();
