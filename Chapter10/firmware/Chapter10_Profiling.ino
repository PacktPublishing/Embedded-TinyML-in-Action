// Chapter 10: Evaluating accuracy, power, and latency
// trade-offs.
//
// Profiles every stage of the Chapter 5 greenhouse monitor on
// the ESP32 in CPU cycles: the DHT22 transaction, the cleaning
// and feature pipeline, each detector, five autoencoders, the
// cost of re-creating an interpreter, the effect of the CPU
// frequency, and the serial output. It then runs the monitor
// and reports how long each window's decision took.

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>
#include <DHT.h>

#include "autoencoder_runner.h"
#include "config.h"
#include "detector_params.h"
#include "detectors.h"
#include "greenhouse_sim.h"
#include "model_data.h"
#include "model_timer.h"
#include "profile_models.h"
#include "sample_cleaner.h"
#include "sim_controls.h"
#include "stage_stats.h"
#include "window_features.h"

DHT dht(Config::PIN_DHT22, DHT22);
StageStats stats;
alignas(16) uint8_t timerArena[Config::ARENA_BYTES];
alignas(16) uint8_t monitorArena[Config::MONITOR_ARENA];

GreenhouseSim greenhouse(Config::SIMULATION_SEED,
                         Config::START_HOUR);
SimControls controls;
SampleCleaner cleaner;
WindowFeatureExtractor extractor;
RangeDetector rangeDetector;
AutoencoderRunner autoencoder;
Confirmation rangeConfirm(Config::CONFIRMATION_WINDOWS);
Confirmation aeConfirm(Config::CONFIRMATION_WINDOWS);
bool monitorReady = false;
bool alarmActive = false;
uint32_t lastSampleMs = 0;
uint32_t windowNumber = 0;

const ModelSpec GREENHOUSE_INT8 = {
    "INT8 autoencoder",
    ModelData::AUTOENCODER_INT8,
    ModelData::AUTOENCODER_INT8_LEN,
    true,
    ModelData::INPUT_SCALE,
    ModelData::INPUT_ZERO_POINT,
    ModelData::OUTPUT_SCALE,
    ModelData::OUTPUT_ZERO_POINT,
};

// The bitwise CRC-32 from Chapter 9's model_runner.cpp.
uint32_t crc32(const unsigned char *data, size_t length) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (int bit = 0; bit < 8; ++bit) {
      crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
  }
  return ~crc;
}

// The timing windows, converted back to raw features.
FeatureVector timingWindow(size_t i) {
  FeatureVector f;
  const float *x =
      ProfileModels::GREENHOUSE_ROWS[i % ProfileModels::ROWS];
  for (size_t k = 0; k < FeatureVector::SIZE; ++k) {
    f.values[k] = x[k] * DetectorParams::FEATURE_SCALE[k] +
                  DetectorParams::FEATURE_MEAN[k];
  }
  return f;
}

// Stages shorter than the timer's resolution are timed as a
// batch of calls, and the total is divided by the count.
void printBatch(const char *stage, uint32_t cycles,
                int calls) {
  const float mhz = static_cast<float>(getCpuFrequencyMhz());
  Serial.printf("%-28s batch of %d: %8.2f us per call\n", stage,
                calls, cycles / mhz / calls);
}

void profileSensor() {
  stats.clear();
  int ok = 0;
  for (int i = 0; i < Config::DHT22_READS; ++i) {
    delay(Config::DHT22_MIN_INTERVAL_MS);
    const uint32_t start = cycleCount();
    const bool read = dht.read(true);  // force a new reading
    stats.add(cycleCount() - start);
    ok += read ? 1 : 0;
  }
  stats.finish();
  stats.print("DHT22 read");
  Serial.printf("  %d of %d reads succeeded\n", ok,
                Config::DHT22_READS);
}

void profilePipeline() {
  GreenhouseSim sim(Config::SIMULATION_SEED, 0.0f);
  SampleCleaner c;
  WindowFeatureExtractor w;
  static StageStats clean, push, features;
  clean.clear();
  push.clear();
  features.clear();
  for (int i = 0; i < Config::PIPELINE_SAMPLES; ++i) {
    const ClimateSample raw = sim.step();
    uint32_t t = cycleCount();
    const CleanSample s =
        c.clean(raw.temperatureC, raw.humidityPct);
    clean.add(cycleCount() - t);
    if (!c.hasReference()) continue;
    t = cycleCount();
    const bool ready = w.push(s);
    push.add(cycleCount() - t);
    if (!ready) continue;
    FeatureVector f;
    t = cycleCount();
    w.features(sim.hourOfDay(), f);
    features.add(cycleCount() - t);
  }
  clean.finish();
  push.finish();
  features.finish();
  {
    GreenhouseSim batchSim(Config::SIMULATION_SEED, 0.0f);
    static ClimateSample raw[200];
    for (ClimateSample &r : raw) r = batchSim.step();
    SampleCleaner bc;
    uint32_t t = cycleCount();
    for (const ClimateSample &r : raw) {
      bc.clean(r.temperatureC, r.humidityPct);
    }
    printBatch("Clean one reading", cycleCount() - t, 200);
  }
  clean.print("Clean one reading");
  push.print("Add reading to window");
  features.print("Compute 13 features");
}

void printBatches() {
  constexpr int N = Config::DETECTOR_RUNS;
  static FeatureVector f[ProfileModels::ROWS];
  for (size_t i = 0; i < ProfileModels::ROWS; ++i) {
    f[i] = timingWindow(i);
  }
  float x[FeatureVector::SIZE];
  ZScoreDetector z;
  volatile bool sink = false;
  uint32_t t = cycleCount();
  for (int r = 0; r < N; ++r) standardise(f[r % 8], x);
  printBatch("Standardise features", cycleCount() - t, N);
  t = cycleCount();
  for (int r = 0; r < N; ++r) {
    sink = rangeDetector.flag(f[r % 8]);
  }
  printBatch("Range threshold", cycleCount() - t, N);
  t = cycleCount();
  for (int r = 0; r < N; ++r) sink = z.score(f[r % 8]) > 3.0f;
  printBatch("Rolling z-score", cycleCount() - t, N);
  standardise(f[0], x);
  t = cycleCount();
  for (int r = 0; r < N; ++r) sink = treeFlag(x);
  printBatch("Decision tree (depth 4)", cycleCount() - t, N);
  (void)sink;
}

void profileDetectors() {
  ZScoreDetector z;
  float x[FeatureVector::SIZE];
  static StageStats st, rng, zs, tree, ae;
  for (StageStats *p : {&st, &rng, &zs, &tree, &ae}) {
    p->clear();
  }
  for (int r = 0; r < Config::DETECTOR_RUNS; ++r) {
    const FeatureVector f = timingWindow(r);
    uint32_t t = cycleCount();
    standardise(f, x);
    st.add(cycleCount() - t);
    t = cycleCount();
    volatile bool a = rangeDetector.flag(f);
    rng.add(cycleCount() - t);
    t = cycleCount();
    volatile float s = z.score(f);
    zs.add(cycleCount() - t);
    t = cycleCount();
    volatile bool b = treeFlag(x);
    tree.add(cycleCount() - t);
    t = cycleCount();
    volatile float e = autoencoder.score(x).score;
    ae.add(cycleCount() - t);
    (void)a;
    (void)s;
    (void)b;
    (void)e;
  }
  for (StageStats *p : {&st, &rng, &zs, &tree, &ae}) {
    p->finish();
  }
  printBatches();
  st.print("Standardise features");
  rng.print("Range threshold");
  zs.print("Rolling z-score");
  tree.print("Decision tree (depth 4)");
  ae.print("Autoencoder score (INT8)");
}

void timeModel(const char *label, const unsigned char *model,
               const float *rows, size_t width) {
  ModelTimer timer;
  if (!timer.begin(model, timerArena, sizeof(timerArena))) {
    Serial.printf("%s: did not start\n", label);
    return;
  }
  timer.timeInvoke(rows, ProfileModels::ROWS, width,
                   Config::DETECTOR_RUNS, stats);
  stats.print(label);
  Serial.printf("  arena %u bytes\n",
                static_cast<unsigned>(timer.arenaUsedBytes()));
}

void profileModels() {
  const float *gh = &ProfileModels::GREENHOUSE_ROWS[0][0];
  const float *pump = &ProfileModels::PUMP_ROWS[0][0];
  timeModel("Greenhouse INT8 Invoke()",
            ModelData::AUTOENCODER_INT8, gh, 13);
  timeModel("Greenhouse float32 Invoke()",
            ProfileModels::GREENHOUSE_FLOAT32, gh, 13);
  timeModel("Pump INT8 Invoke()", ProfileModels::PUMP_INT8,
            pump, 16);
  timeModel("Pump float32 Invoke()",
            ProfileModels::PUMP_FLOAT32, pump, 16);
  timeModel("Pump large INT8 Invoke()",
            ProfileModels::PUMP_LARGE_INT8, pump, 16);

  // What a wake from deep sleep pays before its first
  // inference: building the interpreter again.
  stats.clear();
  for (int i = 0; i < Config::BEGIN_RUNS; ++i) {
    ModelTimer timer;
    const uint32_t t = cycleCount();
    timer.begin(ModelData::AUTOENCODER_INT8, timerArena,
                sizeof(timerArena));
    stats.add(cycleCount() - t);
  }
  stats.finish();
  stats.print("Create interpreter (INT8)");

  // Chapter 9's begin() also checks a CRC-32 of the model.
  stats.clear();
  for (int i = 0; i < Config::BEGIN_RUNS; ++i) {
    const uint32_t t = cycleCount();
    volatile uint32_t crc =
        crc32(ModelData::AUTOENCODER_INT8,
              ModelData::AUTOENCODER_INT8_LEN);
    stats.add(cycleCount() - t);
    (void)crc;
  }
  stats.finish();
  stats.print("CRC-32 of the model bytes");
}

void profileFrequency() {
  const float *gh = &ProfileModels::GREENHOUSE_ROWS[0][0];
  for (uint32_t mhz : {240u, 160u, 80u}) {
    setCpuFrequencyMhz(mhz);
    delay(20);
    Serial.printf("CPU at %lu MHz:\n",
                  static_cast<unsigned long>(
                      getCpuFrequencyMhz()));
    timeModel("  Greenhouse INT8 Invoke()",
              ModelData::AUTOENCODER_INT8, gh, 13);
  }
  setCpuFrequencyMhz(240);
  delay(20);
}

void profileSerial() {
  // A line as long as the monitor's window report.
  const char *line =
      "Timing line, window 12: 25.06 C 64.9 %RH, range ok, "
      "model 0.0070 ok (1739 us)\n";
  static StageStats queued, sent;
  queued.clear();
  sent.clear();
  for (int i = 0; i < Config::SERIAL_LINES; ++i) {
    Serial.flush();
    uint32_t t = cycleCount();
    Serial.print(line);
    queued.add(cycleCount() - t);
    t = cycleCount();
    Serial.flush();
    sent.add(cycleCount() - t);
  }
  queued.finish();
  sent.finish();
  queued.print("Serial.print() of one line");
  sent.print("Serial.flush() after it");
  Serial.printf("  line length %u characters\n",
                static_cast<unsigned>(strlen(line)));
}

void scoreWindow(const FeatureVector &f, uint32_t pipeline) {
  const uint32_t start = cycleCount();
  float x[FeatureVector::SIZE];
  standardise(f, x);
  const bool range = rangeDetector.flag(f);
  const ScoreResult ae = autoencoder.score(x);
  const bool flagged =
      ae.valid && ae.score > DetectorParams::AE_THRESHOLD;
  const bool rangeOk = rangeConfirm.update(range);
  const bool aeOk = aeConfirm.update(flagged);
  const uint32_t decide = cycleCount() - start;

  const uint32_t mhz = getCpuFrequencyMhz();
  const uint32_t minute = greenhouse.minuteOfDay();
  Serial.printf(
      "Window %lu (%02u:%02u): range %s, model %.4f %s, "
      "decision %lu us, pipeline %lu us\n",
      static_cast<unsigned long>(++windowNumber),
      static_cast<unsigned>(minute / 60),
      static_cast<unsigned>(minute % 60), range ? "flag" : "ok",
      ae.score, flagged ? "flag" : "ok",
      static_cast<unsigned long>(decide / mhz),
      static_cast<unsigned long>(pipeline / mhz));
  const bool alarm = rangeOk || aeOk;
  if (alarm && !alarmActive) {
    Serial.printf("ALARM: %s\n",
                  rangeOk ? "range threshold" : "autoencoder");
  }
  alarmActive = alarm;
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
  controls.begin();
  dht.begin();
  Serial.println("Chapter 10 profiling ready.");
  monitorReady = autoencoder.begin(
      GREENHOUSE_INT8, monitorArena, sizeof(monitorArena));
  Serial.printf(
      "CPU %lu MHz, cycle counts below\n",
      static_cast<unsigned long>(getCpuFrequencyMhz()));
  Serial.println("--- Sensor ---");
  profileSensor();
  Serial.println("--- Pipeline ---");
  profilePipeline();
  Serial.println("--- Detectors, per window ---");
  profileDetectors();
  Serial.println("--- Models, Invoke() only ---");
  profileModels();
  Serial.println("--- CPU frequency ---");
  profileFrequency();
  Serial.println("--- Serial output ---");
  profileSerial();
  Serial.println("--- Profile complete ---");
  Serial.println(monitorReady
                     ? "Greenhouse monitor running."
                     : "Greenhouse model not deployed.");
}

void loop() {
  const uint32_t nowMs = millis();
  if (nowMs - lastSampleMs < Config::SAMPLE_PERIOD_MS) return;
  lastSampleMs = nowMs;
  controls.apply(greenhouse);
  const ClimateSample raw = greenhouse.step();
  const uint32_t start = cycleCount();
  const CleanSample clean =
      cleaner.clean(raw.temperatureC, raw.humidityPct);
  if (!cleaner.hasReference()) return;
  if (!extractor.push(clean)) return;
  FeatureVector features;
  extractor.features(greenhouse.hourOfDay(), features);
  const uint32_t pipeline = cycleCount() - start;
  if (monitorReady) scoreWindow(features, pipeline);
}
