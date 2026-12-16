// Generates the Chapter 5 dataset at a longer sampling period.
// The simulator still advances in 30-second steps, but only
// every STRIDE-th reading reaches the pipeline, as on a device
// that wakes less often. Windows keep 20 readings and a hop of
// 10, so they cover STRIDE times as much time. Labels cover
// every simulator step inside the window.
//   sampling_lab <stride> <out.csv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "greenhouse_sim.h"
#include "sample_cleaner.h"
#include "window_features.h"

namespace {

constexpr uint32_t DAY = GreenhouseSim::SAMPLES_PER_DAY;

enum Condition : int {
  NORMAL = 0,
  VENT_STUCK = 1,         // sustained shift
  HEATER_FAILED = 2,      // gradual drift
  IRRIGATION_MISSED = 3,  // contextual
  SENSOR_STUCK = 4,       // collective
};
const char *NAMES[] = {"normal", "vent_stuck", "heater_failed",
                       "irrigation_missed", "sensor_stuck"};

struct Episode {
  std::string split;
  uint32_t seed;
  int condition;
  uint32_t startSample;  // from the beginning of the episode
  uint32_t endSample;
};

FILE *out = nullptr;
uint32_t stride = 1;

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

// Runs one episode: the faulty greenhouse and its fault-free
// twin advance in lockstep. A window is labelled anomalous
// when, at any sample inside it, the true climate differs from
// the twin by more than 1 C or 5 %RH, or the sensor is stuck.
void runEpisode(const Episode &e, uint32_t samples, int id) {
  GreenhouseSim sim(e.seed);
  GreenhouseSim twin(e.seed);
  SampleCleaner cleaner;
  WindowFeatureExtractor extractor;
  bool stuck = false;
  std::vector<uint8_t> effect(
      PipelineConfig::WINDOW_SAMPLES * stride, 0);
  size_t effectHead = 0;
  for (uint32_t i = 0; i < samples; ++i) {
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
    effectHead = (effectHead + 1) % effect.size();
    if (i % stride != 0) continue;  // the device is asleep

    const CleanSample clean =
        cleaner.clean(raw.temperatureC, raw.humidityPct);
    if (!cleaner.hasReference()) continue;
    if (!extractor.push(clean)) continue;
    FeatureVector f;
    extractor.features(sim.hourOfDay(), f);
    int label = 0;
    for (uint8_t k : effect) label |= k;
    std::fprintf(out, "%s,%d,%u,%s,%u,%u,%d,%d",
                 e.split.c_str(), id, e.seed,
                 NAMES[e.condition], i, sim.minuteOfDay(),
                 active ? 1 : 0, label);
    for (float v : f.values) std::fprintf(out, ",%.5f", v);
    std::fprintf(out, "\n");
  }
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 3) return EXIT_FAILURE;
  stride = static_cast<uint32_t>(std::atoi(argv[1]));
  if (stride < 1) return EXIT_FAILURE;
  out = std::fopen(argv[2], "w");
  std::fprintf(out,
               "split,episode,seed,condition,sample,minute,"
               "active,label,t_mean,t_std,t_min,t_max,t_slope,"
               "rh_mean,rh_std,rh_min,rh_max,rh_slope,"
               "held_fraction,hour_sin,hour_cos\n");
  SimRandom pick(5150);
  int id = 0;
  // Normal operation: one week per seed.
  for (uint32_t s = 0; s < 40; ++s)
    runEpisode({"train", 1000 + s, NORMAL, 0, 0}, 7 * DAY,
               id++);
  for (uint32_t s = 0; s < 10; ++s)
    runEpisode({"validation", 2000 + s, NORMAL, 0, 0}, 7 * DAY,
               id++);

  // Fault episodes: two days, the fault starts on day two.
  auto faultEpisodes = [&](const char *split, uint32_t base,
                           int perType, bool includeNormal) {
    for (int c = includeNormal ? 0 : 1; c <= 4; ++c) {
      for (int k = 0; k < perType; ++k) {
        uint32_t start = DAY, end = DAY;
        switch (c) {
          case VENT_STUCK:  // from late morning to the evening
            start = DAY + static_cast<uint32_t>(
                              pick.uniform(9.0f, 12.0f) * 120);
            end = DAY + 19 * 120;
            break;
          case HEATER_FAILED:  // overnight
            start = DAY + static_cast<uint32_t>(
                              pick.uniform(19.0f, 23.0f) * 120);
            end = 2 * DAY + 8 * 120;
            break;
          case IRRIGATION_MISSED:  // both waterings of day two
            start = DAY + 6 * 120;
            end = DAY + 18 * 120;
            break;
          case SENSOR_STUCK:  // two to four hours
            start = DAY + static_cast<uint32_t>(
                              pick.uniform(0.0f, 20.0f) * 120);
            end = start + static_cast<uint32_t>(
                              pick.uniform(2.0f, 4.0f) * 120);
            break;
          default: break;
        }
        runEpisode({split, base + c * 1000 + k, c, start, end},
                   2 * DAY + 9 * 120, id++);
      }
    }
  };
  faultEpisodes("fault_train", 30000, 30, false);
  faultEpisodes("test", 50000, 40, true);
  std::fclose(out);
  return EXIT_SUCCESS;
}
