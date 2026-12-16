#pragma once

#include <stdint.h>

#include "sim_random.h"

// Faults that can be injected into the DHT22 sensor model.
enum class SensorFault : uint8_t {
  None = 0,
  Stuck,     // both readings freeze at their last values
  Dropouts,  // frequent failed reads (NaN)
  Spikes,    // frequent single-sample errors
  RhDrift,   // humidity reading gains a growing offset
  Dead,      // every read fails (Chapter 12)
};

// One DHT22 reading. A failed read returns NaN for both values,
// as the Arduino DHT library does.
struct ClimateSample {
  float temperatureC = 0.0f;
  float humidityPct = 0.0f;
};

// Time-compressed model of a small greenhouse. Each call to
// step() advances the greenhouse by one sample period (30
// seconds). The same code drives the Wokwi demonstration and
// the host-side experiments.
class GreenhouseSim {
 public:
  static constexpr uint32_t SAMPLE_SECONDS = 30;
  static constexpr uint32_t SAMPLES_PER_DAY =
      86400u / SAMPLE_SECONDS;

  explicit GreenhouseSim(uint32_t seed, float startHour = 0.0f);

  // Equipment faults (environmental anomalies).
  void setVentStuckClosed(bool stuck) { ventStuck_ = stuck; }
  void setHeaterFailed(bool failed) { heaterFailed_ = failed; }
  void setIrrigationFailed(bool failed) {
    irrigationFailed_ = failed;
  }

  // Sensor faults.
  void setSensorFault(SensorFault fault);

  // Season (Chapter 12). Day 110 (late April) is the season the
  // models were trained in; the outside climate shifts warmer
  // or colder from there, and the sun grows stronger or weaker.
  void setSeasonDay(float dayOfYear);
  float seasonShiftC() const { return seasonShiftC_; }

  ClimateSample step();

  // True state, for labelling and plotting.
  float hourOfDay() const;
  float airTemperatureC() const { return air_; }
  float airHumidityPct() const;
  bool ventOpen() const { return ventOpen_; }
  bool heaterOn() const { return heaterOn_; }
  bool irrigating() const { return irrigationLeft_ > 0; }
  uint32_t sampleIndex() const { return sample_; }
  // Minutes since midnight, counted from the sample number.
  uint32_t minuteOfDay() const;

 private:
  void newDay();
  float outsideTemperatureC(float hour) const;
  float solar(float hour) const;
  static float saturationHpa(float tempC);

  SimRandom rng_;
  uint32_t sample_ = 0;
  uint32_t startSample_ = 0;  // samples after midnight at start
  float air_ = 16.0f;
  float vapourHpa_ = 14.0f;
  float dayMeanC_ = 14.0f;
  float dayAmplitudeC_ = 5.0f;
  float cloud_ = 0.3f;
  float seasonShiftC_ = 0.0f;
  float sunScale_ = 1.0f;
  bool ventOpen_ = false;
  bool heaterOn_ = false;
  bool ventStuck_ = false;
  bool heaterFailed_ = false;
  bool irrigationFailed_ = false;
  uint16_t irrigationLeft_ = 0;
  SensorFault fault_ = SensorFault::None;
  float stuckT_ = 0.0f;
  float stuckRh_ = 0.0f;
  float rhDrift_ = 0.0f;
  float lastT_ = 0.0f;
  float lastRh_ = 0.0f;
};
