#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "greenhouse_sim.h"
#include "sample_cleaner.h"
#include "window_features.h"

// The incremental features must match a full recomputation for
// every window over several simulated days.
int main() {
  GreenhouseSim sim(11);
  SampleCleaner cleaner;
  WindowFeatureExtractor extractor;
  int windows = 0;
  float worst = 0.0f;
  for (uint32_t i = 0; i < 5 * GreenhouseSim::SAMPLES_PER_DAY;
       ++i) {
    const ClimateSample raw = sim.step();
    const CleanSample clean =
        cleaner.clean(raw.temperatureC, raw.humidityPct);
    if (!cleaner.hasReference()) continue;
    if (!extractor.push(clean)) continue;
    FeatureVector fast, slow;
    extractor.features(sim.hourOfDay(), fast);
    extractor.recompute(sim.hourOfDay(), slow);
    for (int f = 0; f < FeatureVector::SIZE; ++f) {
      const float d =
          std::fabs(fast.values[f] - slow.values[f]);
      if (d > worst) worst = d;
    }
    ++windows;
  }
  std::printf("windows %d, largest difference %.6f\n", windows,
              worst);
  if (windows != 5 * 288 - 1 || worst > 1e-3f) {
    std::printf("FAIL\n");
    return EXIT_FAILURE;
  }
  std::printf("PASS\n");
  return EXIT_SUCCESS;
}
