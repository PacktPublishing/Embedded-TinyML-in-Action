// Host-side experiments for Chapter 4. Every experiment uses
// the same GreenhouseSim, SampleCleaner and
// WindowFeatureExtractor code that runs on the ESP32. Results
// are written as JSON to stdout.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "greenhouse_sim.h"
#include "sample_cleaner.h"
#include "window_features.h"

namespace {

constexpr uint32_t DAY = GreenhouseSim::SAMPLES_PER_DAY;
const uint32_t SEEDS[] = {101, 202, 303, 404, 505};

struct Trace {
  std::vector<float> rawT, rawRh, trueT, trueRh, hour;
  std::vector<uint8_t> irrigating;
};

Trace run(uint32_t seed, uint32_t samples,
          SensorFault fault = SensorFault::None) {
  GreenhouseSim sim(seed);
  sim.setSensorFault(fault);
  Trace t;
  for (uint32_t i = 0; i < samples; ++i) {
    ClimateSample s = sim.step();
    t.rawT.push_back(s.temperatureC);
    t.rawRh.push_back(s.humidityPct);
    t.trueT.push_back(sim.airTemperatureC());
    t.trueRh.push_back(sim.airHumidityPct());
    t.hour.push_back(sim.hourOfDay());
    t.irrigating.push_back(sim.irrigating());
  }
  return t;
}

// Fill failed reads with the previous value so filters see a
// continuous stream (smoothing experiment only).
std::vector<float> filled(const std::vector<float> &x) {
  std::vector<float> y(x);
  for (size_t i = 1; i < y.size(); ++i)
    if (std::isnan(y[i])) y[i] = y[i - 1];
  return y;
}

std::vector<float> movingAverage(const std::vector<float> &x,
                                 int len) {
  std::vector<float> y(x.size());
  double sum = 0;
  for (size_t i = 0; i < x.size(); ++i) {
    sum += x[i];
    if (i >= static_cast<size_t>(len)) sum -= x[i - len];
    const size_t n = std::min<size_t>(i + 1, len);
    y[i] = static_cast<float>(sum / n);
  }
  return y;
}

std::vector<float> median(const std::vector<float> &x,
                          int len) {
  std::vector<float> y(x.size()), w;
  for (size_t i = 0; i < x.size(); ++i) {
    const size_t lo =
        i + 1 >= static_cast<size_t>(len) ? i + 1 - len : 0;
    w.assign(x.begin() + lo, x.begin() + i + 1);
    std::nth_element(w.begin(), w.begin() + w.size() / 2,
                     w.end());
    y[i] = w[w.size() / 2];
  }
  return y;
}

// -------------------------------------------------------------
// Experiment 1: smoothing versus event preservation.
void smoothing() {
  struct Filter {
    const char *name;
    int kind;
    int len;
  };
  const Filter filters[] = {{"none", 0, 1},
                            {"moving average 3", 0, 3},
                            {"moving average 5", 0, 5},
                            {"moving average 9", 0, 9},
                            {"moving average 15", 0, 15},
                            {"median 3", 1, 3},
                            {"median 5", 1, 5}};
  std::printf("  \"smoothing\": [\n");
  bool first = true;
  for (const Filter &f : filters) {
    double noiseSq = 0, retained = 0, delay = 0,
           spikeResidual = 0;
    long noiseN = 0, events = 0, spikes = 0;
    for (uint32_t seed : SEEDS) {
      Trace t = run(seed, 10 * DAY);
      auto rh = filled(t.rawRh);
      auto y = f.kind == 0 ? movingAverage(rh, f.len)
                           : median(rh, f.len);
      for (size_t i = 0; i < y.size(); ++i) {
        noiseSq += (y[i] - t.trueRh[i]) * (y[i] - t.trueRh[i]);
        ++noiseN;
      }
      // Irrigation events: rise from the level just before the
      // event to the peak within the following 40 minutes.
      for (size_t i = 1; i + 80 < y.size(); ++i) {
        if (!(t.irrigating[i] && !t.irrigating[i - 1]))
          continue;
        const float base = t.trueRh[i - 1];
        size_t tp = i, fp = i;
        for (size_t k = i; k < i + 80; ++k) {
          if (t.trueRh[k] > t.trueRh[tp]) tp = k;
          if (y[k] > y[fp]) fp = k;
        }
        const float trueRise = t.trueRh[tp] - base;
        if (trueRise < 3.0f) continue;
        retained += (y[fp] - base) / trueRise;
        delay += static_cast<double>(fp) - tp;
        ++events;
      }
      // Spike residual: temperature stream with frequent
      // spikes.
      Trace s = run(seed, 2 * DAY, SensorFault::Spikes);
      auto ts = filled(s.rawT);
      auto z = f.kind == 0 ? movingAverage(ts, f.len)
                           : median(ts, f.len);
      for (size_t i = 0; i < z.size(); ++i) {
        if (std::fabs(z[i] - s.trueT[i]) > 1.0f)
          ++spikeResidual;
      }
      spikes += static_cast<long>(z.size());
    }
    std::printf(
        "%s    {\"filter\": \"%s\", \"rh_noise_rms\": %.4f, "
        "\"irrigation_rise_retained\": %.4f, "
        "\"peak_delay_samples\": %.2f, "
        "\"spike_samples_off_1c\": %.4f, \"events\": %ld}",
        first ? "" : ",\n", f.name, std::sqrt(noiseSq / noiseN),
        retained / events, delay / events,
        spikeResidual / spikes, events);
    first = false;
  }
  std::printf("\n  ],\n");
}

// -------------------------------------------------------------
// Helpers for window-level experiments.
struct WindowStats {
  double meanErr = 0, stdErr = 0;
  long n = 0, unusable = 0;
};

void trueFeatures(const Trace &t, size_t end, int n,
                  float *out) {
  // Mean and standard deviation of the true temperature over
  // the last n samples ending at index end.
  double s = 0, ss = 0;
  for (size_t i = end + 1 - n; i <= end; ++i) s += t.trueT[i];
  const double m = s / n;
  for (size_t i = end + 1 - n; i <= end; ++i)
    ss += (t.trueT[i] - m) * (t.trueT[i] - m);
  out[0] = static_cast<float>(m);
  out[1] = static_cast<float>(std::sqrt(ss / n));
}

// Experiment 2: handling bad samples.
void badSamples() {
  const char *strategies[] = {
      "no handling", "skip failed reads", "hold last value",
      "range and step check"};
  const SensorFault faults[] = {SensorFault::Dropouts,
                                SensorFault::Spikes};
  const char *faultNames[] = {"frequent failed reads",
                              "frequent spikes"};
  std::printf("  \"bad_samples\": [\n");
  bool first = true;
  for (int fi = 0; fi < 2; ++fi) {
    for (int si = 0; si < 4; ++si) {
      WindowStats st;
      const int N = PipelineConfig::WINDOW_SAMPLES;
      for (uint32_t seed : SEEDS) {
        Trace t = run(seed, 3 * DAY, faults[fi]);
        SampleCleaner cleaner;
        std::vector<float> buf;
        std::vector<size_t> idx;
        float last = NAN;
        for (size_t i = 0; i < t.rawT.size(); ++i) {
          float v = t.rawT[i];
          if (si == 1 && std::isnan(v)) continue;
          if (si == 2) {
            if (std::isnan(v))
              v = last;
            else
              last = v;
            if (std::isnan(v)) continue;
          }
          if (si == 3) {
            CleanSample c =
                cleaner.clean(t.rawT[i], t.rawRh[i]);
            if (!cleaner.hasReference()) continue;
            v = c.temperatureDeci / 10.0f;
          }
          buf.push_back(v);
          idx.push_back(i);
          if (buf.size() < static_cast<size_t>(N)) continue;
          if ((buf.size() - N) % PipelineConfig::HOP_SAMPLES)
            continue;
          double s = 0, ss = 0;
          bool bad = false;
          for (size_t k = buf.size() - N; k < buf.size(); ++k) {
            if (std::isnan(buf[k])) bad = true;
            s += buf[k];
          }
          ++st.n;
          if (bad) {
            ++st.unusable;
            continue;
          }
          const double m = s / N;
          for (size_t k = buf.size() - N; k < buf.size(); ++k)
            ss += (buf[k] - m) * (buf[k] - m);
          float truth[2];
          trueFeatures(t, idx.back(), N, truth);
          st.meanErr += std::fabs(m - truth[0]);
          st.stdErr += std::fabs(std::sqrt(ss / N) - truth[1]);
        }
      }
      const long used = st.n - st.unusable;
      std::printf(
          "%s    {\"fault\": \"%s\", \"strategy\": \"%s\", "
          "\"usable_windows\": %.4f, "
          "\"mean_error_c\": %.4f, \"std_error_c\": %.4f}",
          first ? "" : ",\n", faultNames[fi], strategies[si],
          static_cast<double>(used) / st.n,
          used ? st.meanErr / used : NAN,
          used ? st.stdErr / used : NAN);
      first = false;
    }
  }
  std::printf("\n  ],\n");
}

// Experiment 3: window size.
void windowSize() {
  const int sizes[] = {10, 20, 40, 80};
  std::printf("  \"window_size\": [\n");
  bool first = true;
  for (int N : sizes) {
    double slopeErrSq = 0, visible = 0;
    long nSlope = 0, events = 0;
    for (uint32_t seed : SEEDS) {
      Trace t = run(seed, 10 * DAY);
      SampleCleaner cleaner;
      std::vector<float> rh, temp;
      std::vector<size_t> idx;
      for (size_t i = 0; i < t.rawT.size(); ++i) {
        CleanSample c = cleaner.clean(t.rawT[i], t.rawRh[i]);
        if (!cleaner.hasReference()) continue;
        temp.push_back(c.temperatureDeci / 10.0f);
        rh.push_back(c.humidityDeci / 10.0f);
        idx.push_back(i);
      }
      // Slope error against the noise-free slope of the same
      // window (degrees per hour).
      auto slope = [&](const float *y, int n) {
        double xm = (n - 1) / 2.0, ym = 0, sxy = 0, sxx = 0;
        for (int k = 0; k < n; ++k) ym += y[k];
        ym /= n;
        for (int k = 0; k < n; ++k) {
          sxy += (k - xm) * (y[k] - ym);
          sxx += (k - xm) * (k - xm);
        }
        return sxy / sxx * 120.0;
      };
      std::vector<float> trueWin(N);
      std::vector<double> meanRh;
      for (size_t e = N - 1; e < temp.size(); ++e) {
        for (int k = 0; k < N; ++k)
          trueWin[k] = t.trueT[idx[e + 1 - N + k]];
        const double d = slope(&temp[e + 1 - N], N) -
                         slope(trueWin.data(), N);
        slopeErrSq += d * d;
        ++nSlope;
        double s = 0;
        for (int k = 0; k < N; ++k) s += rh[e + 1 - N + k];
        meanRh.push_back(s / N);
      }
      // Share of each irrigation rise visible in the window
      // mean.
      for (size_t e = 1; e + 120 < meanRh.size(); ++e) {
        const size_t i = idx[e + N - 1];
        if (!(t.irrigating[i] && !t.irrigating[i - 1]))
          continue;
        const float base = t.trueRh[i - 1];
        float truePeak = base, meanPeak = meanRh[e - 1];
        for (size_t k = 0; k < 120; ++k) {
          truePeak = std::max(truePeak, t.trueRh[i + k]);
          meanPeak = std::max<float>(meanPeak, meanRh[e + k]);
        }
        if (truePeak - base < 3.0f) continue;
        visible +=
            (meanPeak - meanRh[e - 1]) / (truePeak - base);
        ++events;
      }
    }
    const int ramBytes = N * (2 + 2 + 1);
    std::printf(
        "%s    {\"samples\": %d, \"minutes\": %d, "
        "\"buffer_bytes\": %d, "
        "\"slope_error_c_per_h\": %.4f, "
        "\"irrigation_rise_in_mean\": %.4f, "
        "\"centre_lag_minutes\": %.1f}",
        first ? "" : ",\n", N, N / 2, ramBytes,
        std::sqrt(slopeErrSq / nSlope), visible / events,
        N / 2.0 * 0.5);
    first = false;
  }
  std::printf("\n  ],\n");
}

// Experiment 4: float running sums drift; integer sums do not.
void runningSums() {
  const int N = PipelineConfig::WINDOW_SAMPLES;
  GreenhouseSim sim(606);
  SampleCleaner cleaner;
  WindowFeatureExtractor exact;
  std::vector<float> ring(N);
  float fsum = 0, fsq = 0;
  int count = 0, head = 0;
  std::printf("  \"running_sums\": [\n");
  bool first = true;
  float worstVar = 0;
  int negative = 0;
  std::vector<float> trueVars;
  for (uint32_t i = 1; i <= 60 * DAY; ++i) {
    ClimateSample s = sim.step();
    CleanSample c =
        cleaner.clean(s.temperatureC, s.humidityPct);
    if (!cleaner.hasReference()) continue;
    const float v = c.temperatureDeci / 10.0f;
    if (count < N) {
      ring[count++] = v;
      fsum += v;
      fsq += v * v;
    } else {
      fsum += v - ring[head];
      fsq += v * v - ring[head] * ring[head];
      ring[head] = v;
      head = (head + 1) % N;
    }
    const bool ready = exact.push(c);
    if (!ready) continue;
    FeatureVector f;
    exact.features(sim.hourOfDay(), f);
    const float fm = fsum / N;
    const float fvar = fsq / N - fm * fm;
    const float trueVar = f.values[T_STD] * f.values[T_STD];
    worstVar = std::max(worstVar, std::fabs(fvar - trueVar));
    if (fvar < 0) ++negative;
    trueVars.push_back(trueVar);
    if (i % DAY < 10) {
      std::printf(
          "%s    {\"day\": %u, "
          "\"float_variance_error\": %.6f, "
          "\"worst_so_far\": %.6f, "
          "\"negative_variances\": %d}",
          first ? "" : ",\n", i / DAY,
          std::fabs(fvar - trueVar), worstVar, negative);
      first = false;
    }
  }
  std::printf("\n  ],\n");
  std::sort(trueVars.begin(), trueVars.end());
  std::printf(
      "  \"running_sums_summary\": {\"windows\": %zu, "
      "\"negative_variances\": %d, "
      "\"worst_error\": %.6f, "
      "\"median_true_variance\": %.6f},\n",
      trueVars.size(), negative, worstVar,
      trueVars[trueVars.size() / 2]);
}

// Experiment 5: storage formats for the window buffer.
void formats() {
  const int N = PipelineConfig::WINDOW_SAMPLES;
  struct Fmt {
    const char *name;
    int bytes;
    float step;
  };
  const Fmt fmts[] = {{"float32", 4, 0.0f},
                      {"int16 tenths", 2, 0.1f},
                      {"int8 half units", 1, 0.5f}};
  std::printf("  \"formats\": [\n");
  bool first = true;
  for (const Fmt &fm : fmts) {
    double meanErr = 0, stdErr = 0, worstStd = 0;
    long n = 0;
    for (uint32_t seed : SEEDS) {
      Trace t = run(seed, 5 * DAY);
      SampleCleaner cleaner;
      std::vector<float> ref, q;
      for (size_t i = 0; i < t.rawT.size(); ++i) {
        CleanSample c = cleaner.clean(t.rawT[i], t.rawRh[i]);
        if (!cleaner.hasReference()) continue;
        const float v = c.temperatureDeci / 10.0f;
        ref.push_back(v);
        q.push_back(fm.step > 0
                        ? std::round(v / fm.step) * fm.step
                        : v);
      }
      for (size_t e = N - 1; e < ref.size();
           e += PipelineConfig::HOP_SAMPLES) {
        double a = 0, b = 0, aa = 0, bb = 0;
        for (int k = 0; k < N; ++k) {
          a += ref[e - k];
          b += q[e - k];
        }
        a /= N;
        b /= N;
        for (int k = 0; k < N; ++k) {
          aa += (ref[e - k] - a) * (ref[e - k] - a);
          bb += (q[e - k] - b) * (q[e - k] - b);
        }
        const double ds =
            std::fabs(std::sqrt(aa / N) - std::sqrt(bb / N));
        meanErr += std::fabs(a - b);
        stdErr += ds;
        worstStd = std::max(worstStd, ds);
        ++n;
      }
    }
    std::printf(
        "%s    {\"format\": \"%s\", "
        "\"bytes_per_value\": %d, "
        "\"window_bytes_two_channels\": %d, "
        "\"mean_error_c\": %.5f, \"std_error_c\": %.5f, "
        "\"worst_std_error_c\": %.4f}",
        first ? "" : ",\n", fm.name, fm.bytes, fm.bytes * N * 2,
        meanErr / n, stdErr / n, worstStd);
    first = false;
  }
  std::printf("\n  ],\n");
}

// Host timing of the incremental and recomputed paths.
void timing() {
  GreenhouseSim sim(707);
  SampleCleaner cleaner;
  WindowFeatureExtractor w;
  std::vector<ClimateSample> raw;
  for (uint32_t i = 0; i < 20 * DAY; ++i)
    raw.push_back(sim.step());
  FeatureVector f;
  volatile float sink = 0;
  auto t0 = std::chrono::steady_clock::now();
  long windows = 0;
  for (auto &s : raw) {
    CleanSample c =
        cleaner.clean(s.temperatureC, s.humidityPct);
    if (!cleaner.hasReference()) continue;
    if (w.push(c)) {
      w.features(12.0f, f);
      sink += f.values[0];
      ++windows;
    }
  }
  auto t1 = std::chrono::steady_clock::now();
  SampleCleaner c2;
  WindowFeatureExtractor w2;
  for (auto &s : raw) {
    CleanSample c = c2.clean(s.temperatureC, s.humidityPct);
    if (!c2.hasReference()) continue;
    if (w2.push(c)) {
      w2.recompute(12.0f, f);
      sink += f.values[0];
    }
  }
  auto t2 = std::chrono::steady_clock::now();
  const double a =
      std::chrono::duration<double, std::micro>(t1 - t0)
          .count();
  const double b =
      std::chrono::duration<double, std::micro>(t2 - t1)
          .count();
  std::printf(
      "  \"host_timing\": {\"samples\": %zu, \"windows\": %ld, "
      "\"incremental_us\": %.1f, \"recompute_us\": %.1f}\n",
      raw.size(), windows, a, b);
}

// Raw and true readings for the smoothing figure.
void trace(const char *path) {
  FILE *out = std::fopen(path, "w");
  std::fprintf(out,
               "run,sample,hour,raw_t,raw_rh,true_t,true_rh\n");
  const SensorFault faults[] = {SensorFault::None,
                                SensorFault::Spikes};
  for (int run = 0; run < 2; ++run) {
    Trace t =
        run == 0 ? ::run(101, DAY) : ::run(101, DAY, faults[1]);
    for (size_t i = 0; i < t.rawT.size(); ++i) {
      std::fprintf(out, "%d,%zu,%.4f,%.1f,%.1f,%.3f,%.3f\n",
                   run, i, t.hour[i], t.rawT[i], t.rawRh[i],
                   t.trueT[i], t.trueRh[i]);
    }
  }
  std::fclose(out);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc == 3 && std::string(argv[1]) == "trace") {
    trace(argv[2]);
    return 0;
  }
  std::printf("{\n");
  smoothing();
  badSamples();
  windowSize();
  runningSums();
  formats();
  timing();
  std::printf("}\n");
  return 0;
}
