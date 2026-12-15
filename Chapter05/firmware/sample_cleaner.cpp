#include "sample_cleaner.h"

#include <math.h>

#include "pipeline_config.h"

using namespace PipelineConfig;

int16_t toDeci(float value) {
  return static_cast<int16_t>(lroundf(value * 10.0f));
}

RejectReason SampleCleaner::check(float temperatureC,
                                  float humidityPct) const {
  if (isnan(temperatureC) || isnan(humidityPct)) {
    return RejectReason::FailedRead;
  }
  if (temperatureC < MIN_TEMPERATURE_C ||
      temperatureC > MAX_TEMPERATURE_C ||
      humidityPct < MIN_HUMIDITY_PCT ||
      humidityPct > MAX_HUMIDITY_PCT) {
    return RejectReason::OutOfRange;
  }
  if (hasReference_ && heldInRow_ < MAX_HELD_SAMPLES) {
    const float stepC =
        fabsf(temperatureC - last_.temperatureDeci / 10.0f);
    const float stepPct =
        fabsf(humidityPct - last_.humidityDeci / 10.0f);
    if (stepC > MAX_STEP_C || stepPct > MAX_STEP_PCT) {
      return RejectReason::ImplausibleStep;
    }
  }
  return RejectReason::None;
}

CleanSample SampleCleaner::clean(float temperatureC,
                                 float humidityPct) {
  lastReason_ = check(temperatureC, humidityPct);

  if (lastReason_ == RejectReason::None) {
    last_.temperatureDeci = toDeci(temperatureC);
    last_.humidityDeci = toDeci(humidityPct);
    last_.held = false;
    hasReference_ = true;
    heldInRow_ = 0;
    return last_;
  }

  ++rejected_;
  if (heldInRow_ < 255) ++heldInRow_;
  CleanSample held = last_;
  held.held = true;
  return held;
}
