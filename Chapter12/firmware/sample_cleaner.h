#pragma once

#include <stdint.h>

// Reading after cleaning, stored in tenths of a unit. The DHT22
// resolves 0.1 C and 0.1 %RH, so int16 tenths lose nothing.
struct CleanSample {
  int16_t temperatureDeci = 0;
  int16_t humidityDeci = 0;
  bool held =
      false;  // true when the last valid value is reused
};

enum class RejectReason : uint8_t {
  None = 0,
  FailedRead,
  OutOfRange,
  ImplausibleStep,
};

// Validates each raw reading and replaces rejected ones with
// the last valid reading.
class SampleCleaner {
 public:
  CleanSample clean(float temperatureC, float humidityPct);

  RejectReason lastReason() const { return lastReason_; }
  bool hasReference() const { return hasReference_; }
  uint32_t rejectedCount() const { return rejected_; }

 private:
  RejectReason check(float temperatureC,
                     float humidityPct) const;

  CleanSample last_;
  bool hasReference_ = false;
  uint8_t heldInRow_ = 0;
  uint32_t rejected_ = 0;
  RejectReason lastReason_ = RejectReason::None;
};

int16_t toDeci(float value);
