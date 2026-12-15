// Chapter 6: Training and optimising TinyML models for resource efficiency.
//
// A motor vibration monitor that runs an INT8 autoencoder on an ESP32.
// At start-up it measures each model variant on the device (flash, tensor
// arena, inference time) and checks that the deployed model reproduces the
// scores computed in Python. It then scores one vibration window per period
// and confirms anomalies over consecutive windows.

#include <Arduino.h>

#include "anomaly_decision.h"
#include "autoencoder_runner.h"
#include "config.h"
#include "model_data.h"
#include "motor_vibration_sim.h"
#include "parity_vectors.h"
#include "sim_controls.h"
#include "vibration_config.h"
#include "vibration_features.h"

const ModelSpec DEPLOYED_INT8 = {
    "deployed INT8", ModelData::DEPLOYED_INT8, ModelData::DEPLOYED_INT8_LEN, true,
    ModelData::DEPLOYED_INT8_INPUT_SCALE, ModelData::DEPLOYED_INT8_INPUT_ZERO_POINT,
    ModelData::DEPLOYED_INT8_OUTPUT_SCALE, ModelData::DEPLOYED_INT8_OUTPUT_ZERO_POINT};

const ModelSpec DEPLOYED_FLOAT32 = {
    "deployed float32", ModelData::DEPLOYED_FLOAT32, ModelData::DEPLOYED_FLOAT32_LEN,
    false, 0.0f, 0, 0.0f, 0};

const ModelSpec LARGE_INT8 = {
    "64-6 INT8", ModelData::LARGE_INT8, ModelData::LARGE_INT8_LEN, true,
    ModelData::LARGE_INT8_INPUT_SCALE, ModelData::LARGE_INT8_INPUT_ZERO_POINT,
    ModelData::LARGE_INT8_OUTPUT_SCALE, ModelData::LARGE_INT8_OUTPUT_ZERO_POINT};

alignas(16) uint8_t deployedArena[Config::DEPLOYED_ARENA_BYTES];
alignas(16) uint8_t benchmarkArena[Config::BENCHMARK_ARENA_BYTES];

MotorVibrationSim motor(Config::SIMULATION_SEED);
SimControls controls;
StreamingFeatures features;
AutoencoderRunner detector;
AnomalyDecision decision(ModelData::THRESHOLD_INT8);

uint32_t lastWindowMs = 0;
uint32_t windowNumber = 0;
bool detectorReady = false;

// Measures one model variant: flash size, arena use, and mean inference time.
void benchmarkModel(const ModelSpec &spec) {
  AutoencoderRunner runner;
  if (!runner.begin(spec, benchmarkArena, sizeof(benchmarkArena))) {
    Serial.printf("  %-17s failed to initialise\n", spec.name);
    return;
  }
  for (int i = 0; i < 5; ++i) runner.score(Parity::FEATURES[0]);  // warm-up

  uint64_t totalUs = 0;
  for (int i = 0; i < Config::BENCHMARK_RUNS; ++i) {
    totalUs += runner.score(Parity::FEATURES[i % Parity::COUNT]).inferenceUs;
  }
  Serial.printf("  %-17s model %5u bytes, arena %5u bytes, inference %4lu us\n",
                spec.name, static_cast<unsigned>(spec.length),
                static_cast<unsigned>(runner.arenaUsedBytes()),
                static_cast<unsigned long>(totalUs / Config::BENCHMARK_RUNS));
}

// Float32 check: every score must match the Python score to 0.01%.
bool checkFloatParity(AutoencoderRunner &runner) {
  size_t matching = 0;
  float worst = 0.0f;
  for (size_t i = 0; i < Parity::COUNT; ++i) {
    const float score = runner.score(Parity::FEATURES[i]).score;
    const float relative = fabsf(score - Parity::FLOAT32_SCORE[i]) /
                           fmaxf(Parity::FLOAT32_SCORE[i], 1e-6f);
    if (relative > worst) worst = relative;
    if (relative <= 1e-4f) ++matching;
  }
  const bool pass = matching == Parity::COUNT;
  Serial.printf("Parity check (float32): %u/%u scores match, largest relative "
                "difference %.6f: %s\n",
                static_cast<unsigned>(matching),
                static_cast<unsigned>(Parity::COUNT), worst, pass ? "PASS" : "FAIL");
  return pass;
}

// INT8 check. The ESP32 kernels (CMSIS-NN) and the Python interpreter round
// intermediate results slightly differently, so a hidden value can differ by
// one quantisation step and the decoder can enlarge that difference. The
// check therefore requires every anomaly decision to match and every score
// to stay within 10% of the threshold, and reports how close the raw
// outputs are.
bool checkInt8Parity(AutoencoderRunner &runner) {
  constexpr size_t n = VibrationConfig::FEATURE_COUNT;
  size_t identical = 0;
  int largestStep = 0;
  size_t sameDecision = 0;
  float worstScore = 0.0f;
  for (size_t i = 0; i < Parity::COUNT; ++i) {
    const float score = runner.score(Parity::FEATURES[i]).score;
    for (size_t k = 0; k < n; ++k) {
      const int step =
          abs(runner.rawOutput(k) - Parity::INT8_OUTPUT[i][k]);
      if (step == 0) ++identical;
      if (step > largestStep) largestStep = step;
    }
    const float gap = fabsf(score - Parity::INT8_SCORE[i]);
    worstScore = fmaxf(worstScore, gap);
    if ((score > ModelData::THRESHOLD_INT8) ==
        (Parity::INT8_SCORE[i] > ModelData::THRESHOLD_INT8)) {
      ++sameDecision;
    }
  }
  const float limit = 0.1f * ModelData::THRESHOLD_INT8;
  const bool pass =
      sameDecision == Parity::COUNT && worstScore <= limit;
  Serial.printf("Parity check (INT8): %u/%u decisions match, "
                "largest score difference %.4f, %u/%u outputs "
                "identical (largest step %d): %s\n",
                static_cast<unsigned>(sameDecision),
                static_cast<unsigned>(Parity::COUNT),
                worstScore, static_cast<unsigned>(identical),
                static_cast<unsigned>(Parity::COUNT * n),
                largestStep, pass ? "PASS" : "FAIL");
  return pass;
}

void runStartupChecks() {
  Serial.printf("Op resolver: %s\n",
#if USE_ALL_OPS_RESOLVER
                "AllOpsResolver (every kernel)"
#else
                "MicroMutableOpResolver (FullyConnected only)"
#endif
  );
  Serial.printf("Streaming feature state: %u bytes (a buffered window needs %u bytes)\n",
                static_cast<unsigned>(sizeof(StreamingFeatures)),
                static_cast<unsigned>(VibrationConfig::WINDOW_SAMPLES *
                                      VibrationConfig::AXES * sizeof(float)));

  Serial.printf("Model benchmark (%d runs each):\n", Config::BENCHMARK_RUNS);
  benchmarkModel(DEPLOYED_INT8);
  benchmarkModel(DEPLOYED_FLOAT32);
  benchmarkModel(LARGE_INT8);

  {
    AutoencoderRunner floatRunner;
    if (floatRunner.begin(DEPLOYED_FLOAT32, benchmarkArena, sizeof(benchmarkArena))) {
      checkFloatParity(floatRunner);
    }
  }

  detectorReady = detector.begin(DEPLOYED_INT8, deployedArena, sizeof(deployedArena));
  if (!detectorReady) {
    Serial.println("Deployed model: failed to initialise");
    return;
  }
  Serial.printf("Deployed model: %s INT8, arena %u of %u bytes used\n",
                ModelData::DEPLOYED_SHAPE,
                static_cast<unsigned>(detector.arenaUsedBytes()),
                static_cast<unsigned>(sizeof(deployedArena)));
  checkInt8Parity(detector);
  Serial.printf("Anomaly threshold: %.4f (INT8)\n", ModelData::THRESHOLD_INT8);
}

void scoreWindow() {
  controls.apply(motor);
  motor.beginWindow();
  features.begin(motor.reportedSpeedHz());

  // Feature extraction is timed separately from the simulated sensor.
  uint32_t featureUs = 0;
  while (!features.complete()) {
    const VibrationSample sample = motor.step();
    const uint32_t start = micros();
    features.add(sample);
    featureUs += micros() - start;
  }
  const uint32_t start = micros();
  const FeatureVector f = features.compute();
  featureUs += micros() - start;

  float standardised[VibrationConfig::FEATURE_COUNT];
  standardise(f, ModelData::FEATURE_MEAN, ModelData::FEATURE_SCALE, standardised);
  const ScoreResult result = detector.score(standardised);
  const MonitorState state = decision.update(result.score);

  ++windowNumber;
  Serial.printf("\n--- Window %lu ---\n", static_cast<unsigned long>(windowNumber));
  Serial.printf("Load: %.2f, shaft speed: %.2f Hz\n", motor.load(),
                motor.reportedSpeedHz());
  Serial.printf("Anomaly score:     %.4f (threshold %.4f)\n", result.score,
                decision.threshold());
  Serial.printf("Largest residual:  %s\n", featureName(result.largestResidual));
  Serial.printf("Feature time:      %lu us\n", static_cast<unsigned long>(featureUs));
  Serial.printf("Inference time:    %lu us\n",
                static_cast<unsigned long>(result.inferenceUs));
  Serial.printf("Monitor state:     %s\n", monitorStateName(state));
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
  controls.begin();

  Serial.println("Chapter 6 vibration monitor ready.");
  runStartupChecks();
  Serial.println("Monitoring started.");
}

void loop() {
  if (!detectorReady) return;
  const uint32_t now = millis();
  if (static_cast<uint32_t>(now - lastWindowMs) < Config::WINDOW_PERIOD_MS) return;
  lastWindowMs = now;
  scoreWindow();
}
