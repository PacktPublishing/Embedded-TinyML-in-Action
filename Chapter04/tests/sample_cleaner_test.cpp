#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "sample_cleaner.h"

namespace {
int failures = 0;

void expect(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}
}  // namespace

int main() {
  SampleCleaner c;

  CleanSample s = c.clean(NAN, NAN);
  expect(!c.hasReference() &&
             c.lastReason() == RejectReason::FailedRead,
         "failed read before any valid sample");

  s = c.clean(21.3f, 65.0f);
  expect(c.hasReference() && !s.held &&
             s.temperatureDeci == 213 && s.humidityDeci == 650,
         "valid sample stored as tenths");

  s = c.clean(NAN, NAN);
  expect(s.held && s.temperatureDeci == 213 &&
             c.lastReason() == RejectReason::FailedRead,
         "failed read holds the last valid value");

  s = c.clean(85.0f, 65.0f);
  expect(s.held && c.lastReason() == RejectReason::OutOfRange,
         "out-of-range temperature rejected");

  s = c.clean(21.4f, 105.0f);
  expect(s.held && c.lastReason() == RejectReason::OutOfRange,
         "out-of-range humidity rejected");

  s = c.clean(31.0f, 65.0f);
  expect(
      s.held && c.lastReason() == RejectReason::ImplausibleStep,
      "9.7 C jump in 30 s rejected");

  s = c.clean(22.9f, 66.0f);
  expect(!s.held && s.temperatureDeci == 229,
         "1.6 C change accepted");

  // A real level change is accepted after six held samples.
  for (int i = 0; i < 6; ++i) c.clean(26.0f, 66.0f);
  s = c.clean(26.0f, 66.0f);
  expect(!s.held && s.temperatureDeci == 260,
         "new level accepted after six rejections");

  expect(c.rejectedCount() == 11, "rejections counted");

  std::printf(failures ? "FAILED\n" : "ALL PASSED\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
