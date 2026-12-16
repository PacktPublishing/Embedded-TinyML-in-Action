#include "greenhouse_sim.h"

#include <math.h>

namespace {

constexpr float PI_F = 3.14159265f;

// Thermal model, per 30-second sample.
constexpr float LEAK = 0.0040f;  // heat exchange, vents closed
constexpr float VENT_LEAK =
    0.0200f;  // heat exchange, vents open
constexpr float SOLAR_GAIN = 0.0650f;  // heating at full sun
constexpr float HEATER_GAIN = 0.0450f;

// Seasons (Chapter 12): outside temperature swing and the
// change in sunshine between the training season and midsummer.
constexpr float SEASON_AMPLITUDE_C = 8.5f;
constexpr float SEASON_SUN = 0.30f;

// Climate controller set points.
constexpr float VENT_OPEN_C = 26.0f;
constexpr float VENT_CLOSE_C = 24.0f;
constexpr float HEATER_ON_C = 16.0f;
constexpr float HEATER_OFF_C = 17.5f;

// Moisture model (water vapour pressure, hPa).
constexpr float TRANSPIRATION = 0.045f;
constexpr float MOISTURE_LOSS = 0.0025f;
constexpr float VENT_MOISTURE_LOSS = 0.0150f;
constexpr float IRRIGATION_RATE = 0.120f;
constexpr float OUTSIDE_VAPOUR_HPA = 11.0f;

// Irrigation runs twice a day for 10 minutes.
constexpr float IRRIGATION_HOURS[2] = {6.5f, 14.0f};
constexpr uint16_t IRRIGATION_SAMPLES = 20;

// DHT22 behaviour.
constexpr float NOISE_T = 0.08f;
constexpr float NOISE_RH = 0.40f;
constexpr float FAIL_PROBABILITY = 0.003f;
constexpr float SPIKE_PROBABILITY = 0.0005f;

float round1(float value) {
  return roundf(value * 10.0f) / 10.0f;
}

}  // namespace

GreenhouseSim::GreenhouseSim(uint32_t seed, float startHour)
    : rng_(seed),
      startSample_(static_cast<uint32_t>(startHour * 120.0f)) {
  newDay();
  air_ = outsideTemperatureC(startHour) + 4.0f;
  if (air_ < HEATER_OFF_C) air_ = HEATER_OFF_C;
  vapourHpa_ = 0.75f * saturationHpa(air_);
}

void GreenhouseSim::newDay() {
  dayMeanC_ = rng_.uniform(11.0f, 17.0f);
  dayAmplitudeC_ = rng_.uniform(3.5f, 6.5f);
  cloud_ = rng_.uniform(0.0f, 0.9f);
}

float GreenhouseSim::hourOfDay() const {
  const uint32_t inDay =
      (startSample_ + sample_) % SAMPLES_PER_DAY;
  return static_cast<float>(inDay) * SAMPLE_SECONDS / 3600.0f;
}

uint32_t GreenhouseSim::minuteOfDay() const {
  const uint32_t inDay =
      (startSample_ + sample_) % SAMPLES_PER_DAY;
  return inDay * SAMPLE_SECONDS / 60;
}

float GreenhouseSim::airHumidityPct() const {
  float rh = 100.0f * vapourHpa_ / saturationHpa(air_);
  return rh > 99.0f ? 99.0f : rh;
}

void GreenhouseSim::setSeasonDay(float dayOfYear) {
  // Zero at day 110, warmest in late July, coldest in late
  // January.
  const float phase =
      sinf(2.0f * PI_F * (dayOfYear - 110.0f) / 365.0f);
  seasonShiftC_ = SEASON_AMPLITUDE_C * phase;
  sunScale_ = 1.0f + SEASON_SUN * phase;
}

float GreenhouseSim::outsideTemperatureC(float hour) const {
  // Coolest around 03:00, warmest around 15:00.
  return dayMeanC_ + seasonShiftC_ +
         dayAmplitudeC_ *
             sinf(2.0f * PI_F * (hour - 9.0f) / 24.0f);
}

float GreenhouseSim::solar(float hour) const {
  if (hour < 6.0f || hour > 18.0f) return 0.0f;
  const float elevation = sinf(PI_F * (hour - 6.0f) / 12.0f);
  return sunScale_ * elevation * (1.0f - 0.7f * cloud_);
}

float GreenhouseSim::saturationHpa(float tempC) {
  return 6.112f * expf(17.62f * tempC / (243.12f + tempC));
}

void GreenhouseSim::setSensorFault(SensorFault fault) {
  fault_ = fault;
  stuckT_ = lastT_;
  stuckRh_ = lastRh_;
  rhDrift_ = 0.0f;
}

ClimateSample GreenhouseSim::step() {
  const float hour = hourOfDay();
  const float sun = solar(hour);

  // Climate controller with hysteresis.
  if (air_ > VENT_OPEN_C) ventOpen_ = true;
  if (air_ < VENT_CLOSE_C) ventOpen_ = false;
  if (ventStuck_) ventOpen_ = false;
  if (air_ < HEATER_ON_C) heaterOn_ = true;
  if (air_ > HEATER_OFF_C) heaterOn_ = false;
  const bool heating = heaterOn_ && !heaterFailed_;

  // Scheduled irrigation.
  for (float start : IRRIGATION_HOURS) {
    const float since = hour - start;
    if (since >= 0.0f && since < SAMPLE_SECONDS / 3600.0f &&
        !irrigationFailed_) {
      irrigationLeft_ = IRRIGATION_SAMPLES;
    }
  }

  // Heat balance.
  const float leak = ventOpen_ ? VENT_LEAK : LEAK;
  air_ += leak * (outsideTemperatureC(hour) - air_);
  air_ += SOLAR_GAIN * sun;
  if (heating) air_ += HEATER_GAIN;

  // Moisture balance.
  const float loss =
      ventOpen_ ? VENT_MOISTURE_LOSS : MOISTURE_LOSS;
  vapourHpa_ += TRANSPIRATION * sun;
  vapourHpa_ -= loss * (vapourHpa_ - OUTSIDE_VAPOUR_HPA);
  if (irrigationLeft_ > 0) {
    vapourHpa_ += IRRIGATION_RATE;
    --irrigationLeft_;
  }
  const float ceiling = 0.99f * saturationHpa(air_);
  if (vapourHpa_ > ceiling) vapourHpa_ = ceiling;

  ++sample_;
  // New weather begins at midnight.
  if ((startSample_ + sample_) % SAMPLES_PER_DAY == 0) newDay();

  // Sensor model.
  ClimateSample out;
  out.temperatureC = round1(air_ + rng_.normal(0.0f, NOISE_T));
  out.humidityPct =
      round1(airHumidityPct() + rng_.normal(0.0f, NOISE_RH));

  float failChance = FAIL_PROBABILITY;
  float spikeChance = SPIKE_PROBABILITY;
  switch (fault_) {
    case SensorFault::None:
      break;
    case SensorFault::Stuck:
      out.temperatureC = stuckT_;
      out.humidityPct = stuckRh_;
      failChance = 0.0f;
      spikeChance = 0.0f;
      break;
    case SensorFault::Dropouts:
      failChance = 0.25f;
      break;
    case SensorFault::Dead:
      failChance = 1.0f;
      break;
    case SensorFault::Spikes:
      spikeChance = 0.08f;
      break;
    case SensorFault::RhDrift:
      rhDrift_ += 0.01f;
      out.humidityPct = round1(out.humidityPct + rhDrift_);
      break;
  }

  if (rng_.uniform() < spikeChance) {
    const float sign = rng_.uniform() < 0.5f ? -1.0f : 1.0f;
    out.temperatureC = round1(out.temperatureC +
                              sign * rng_.uniform(5.0f, 15.0f));
  }
  if (out.humidityPct > 99.9f) out.humidityPct = 99.9f;
  if (out.humidityPct < 0.0f) out.humidityPct = 0.0f;

  if (fault_ != SensorFault::Stuck) {
    lastT_ = out.temperatureC;
    lastRh_ = out.humidityPct;
  }
  if (rng_.uniform() < failChance) {
    out.temperatureC = NAN;
    out.humidityPct = NAN;
  }
  return out;
}
