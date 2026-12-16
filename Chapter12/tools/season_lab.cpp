// Generates the Chapter 12 seasonal dataset: the Chapter 5
// greenhouse, pipeline and fault episodes, repeated through a
// year in which the outside climate changes with the seasons.
// Each window is labelled as in Chapter 5, by comparing the
// greenhouse with a fault-free twin that shares its seed.
//   season_lab <out.csv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "greenhouse_sim.h"
#include "sample_cleaner.h"
#include "window_features.h"

namespace {

constexpr uint32_t DAY = GreenhouseSim::SAMPLES_PER_DAY;
constexpr int WEEKS = 52;
constexpr int FAULT_SETS =
    2;  // fault episodes per type, per week

enum Condition : int {
  NORMAL = 0,
  VENT_STUCK = 1,
  HEATER_FAILED = 2,
  IRRIGATION_MISSED = 3,
  SENSOR_STUCK = 4,
};
const char *NAMES[] = {"normal", "vent_stuck", "heater_failed",
                       "irrigation_missed", "sensor_stuck"};

struct Episode {
  std::string split;
  int week;
  float startDay;  // day of the year when the episode begins
  uint32_t seed;
  int condition;
  uint32_t startSample;
  uint32_t endSample;
};

FILE *out = nullptr;

void apply(GreenhouseSim &sim, int condition, bool active,
           bool &sensorStuckActive) {
  sim.setVentStuckClosed(condition == VENT_STUCK && active);
  sim.setHeaterFailed(condition == HEATER_FAILED && active);
  sim.setIrrigationFailed(condition == IRRIGATION_MISSED &&
                          active);
  const bool stuck = condition == SENSOR_STUCK && active;
  if (stuck != sensorStuckActive) {
    sim.setSensorFault(stuck ? SensorFault::Stuck
                             : SensorFault::None);
    sensorStuckActive = stuck;
  }
}

void runEpisode(const Episode &e, uint32_t samples, int id) {
  GreenhouseSim sim(e.seed);
  GreenhouseSim twin(e.seed);
  SampleCleaner cleaner;
  WindowFeatureExtractor extractor;
  bool stuck = false;
  uint8_t effect[PipelineConfig::WINDOW_SAMPLES] = {};
  uint8_t effectHead = 0;
  for (uint32_t i = 0; i < samples; ++i) {
    // The season moves on once a day, at midnight.
    if (i % DAY == 0) {
      const float doy =
          e.startDay + static_cast<float>(i / DAY);
      sim.setSeasonDay(doy);
      twin.setSeasonDay(doy);
    }
    const bool active = e.condition != NORMAL &&
                        i >= e.startSample && i < e.endSample;
    apply(sim, e.condition, active, stuck);
    const ClimateSample raw = sim.step();
    twin.step();
    const bool differs =
        std::fabs(sim.airTemperatureC() -
                  twin.airTemperatureC()) > 1.0f ||
        std::fabs(sim.airHumidityPct() -
                  twin.airHumidityPct()) > 5.0f ||
        stuck;
    effect[effectHead] = differs;
    effectHead =
        (effectHead + 1) % PipelineConfig::WINDOW_SAMPLES;

    const CleanSample clean =
        cleaner.clean(raw.temperatureC, raw.humidityPct);
    if (!cleaner.hasReference()) continue;
    if (!extractor.push(clean)) continue;
    FeatureVector f;
    extractor.features(sim.hourOfDay(), f);
    int label = 0;
    for (uint8_t k : effect) label |= k;
    std::fprintf(out, "%s,%d,%d,%.2f,%u,%s,%u,%u,%d,%d",
                 e.split.c_str(), e.week, id,
                 e.startDay + static_cast<float>(i) / DAY,
                 e.seed, NAMES[e.condition], i,
                 sim.minuteOfDay(), active ? 1 : 0, label);
    for (float v : f.values) std::fprintf(out, ",%.5f", v);
    std::fprintf(out, "\n");
  }
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) return EXIT_FAILURE;
  out = std::fopen(argv[1], "w");
  std::fprintf(out,
               "split,week,episode,day,seed,condition,sample,"
               "minute,active,label,t_mean,t_std,t_min,t_max,"
               "t_slope,rh_mean,rh_std,rh_min,rh_max,rh_slope,"
               "held_fraction,hour_sin,hour_cos\n");
  SimRandom pick(1212);
  int id = 0;
  // The year starts on 1 January; week w covers days 7w to
  // 7w+6.
  for (int w = 0; w < WEEKS; ++w) {
    const float day = 7.0f * w;
    // A normal week seen by the deployed device, and a normal
    // week from a reference unit that streams its features.
    runEpisode({"device", w, day, 70000u + w, NORMAL, 0, 0},
               7 * DAY, id++);
    runEpisode({"reference", w, day, 80000u + w, NORMAL, 0, 0},
               7 * DAY, id++);
    // Fault episodes, as in Chapter 5: the fault starts on day
    // two of a two-day episode.
    for (int c = 1; c <= 4; ++c) {
      for (int k = 0; k < FAULT_SETS; ++k) {
        uint32_t start = DAY, end = DAY;
        switch (c) {
          case VENT_STUCK:
            start = DAY + static_cast<uint32_t>(
                              pick.uniform(9.0f, 12.0f) * 120);
            end = DAY + 19 * 120;
            break;
          case HEATER_FAILED:
            start = DAY + static_cast<uint32_t>(
                              pick.uniform(19.0f, 23.0f) * 120);
            end = 2 * DAY + 8 * 120;
            break;
          case IRRIGATION_MISSED:
            start = DAY + 6 * 120;
            end = DAY + 18 * 120;
            break;
          case SENSOR_STUCK:
            start = DAY + static_cast<uint32_t>(
                              pick.uniform(0.0f, 20.0f) * 120);
            end = start + static_cast<uint32_t>(
                              pick.uniform(2.0f, 4.0f) * 120);
            break;
          default:
            break;
        }
        const float faultDay =
            day + 2.0f * k + 1.0f * (c - 1) / 4;
        runEpisode(
            {"fault", w, faultDay,
             90000u + 100u * w + 10u * c + k, c, start, end},
            2 * DAY + 9 * 120, id++);
      }
    }
  }
  std::fclose(out);
  return EXIT_SUCCESS;
}
