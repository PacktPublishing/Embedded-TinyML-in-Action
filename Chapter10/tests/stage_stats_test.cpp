// Host test for the profiling statistics.
//   c++ -std=gnu++11 -Itools/host_stub -Ifirmware \
//     tests/stage_stats_test.cpp firmware/stage_stats.cpp
#include <cstdio>
#include <cstdlib>

#include "Arduino.h"
#include "stage_stats.h"

namespace host {
uint32_t nowMs = 0;
int pins[64] = {};
uint32_t cpuMhz = 240;
}  // namespace host
HostSerial Serial;
HostEsp ESP;

namespace {
int failures = 0;
void expect(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}
}  // namespace

int main() {
  static StageStats s;
  const uint32_t values[] = {50, 10, 40, 20, 30};
  for (uint32_t v : values) s.add(v);
  s.finish();
  expect(s.count() == 5, "five samples kept");
  expect(s.minCycles() == 10, "minimum");
  expect(s.medianCycles() == 30, "median");
  expect(s.maxCycles() == 50, "maximum");

  s.clear();
  for (size_t i = 0; i < StageStats::CAPACITY + 10; ++i) {
    s.add(static_cast<uint32_t>(i));
  }
  expect(s.count() == StageStats::CAPACITY,
         "extra samples are dropped, not written past the end");
  std::printf(failures ? "FAILED\n" : "ALL PASSED\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
