#include "autoencoder_runner.h"

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include <math.h>
#include <new>

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#if USE_ALL_OPS_RESOLVER
#include "tensorflow/lite/micro/all_ops_resolver.h"
#endif

namespace {

#if USE_ALL_OPS_RESOLVER
// Registers every kernel in the library. Convenient, but the
// linker must keep all of them in flash.
tflite::AllOpsResolver &resolver() {
  static tflite::AllOpsResolver r;
  return r;
}
#else
// Registers only the one operator the autoencoder uses.
tflite::MicroMutableOpResolver<1> &resolver() {
  static tflite::MicroMutableOpResolver<1> r;
  static bool initialised = false;
  if (!initialised) {
    r.AddFullyConnected();
    initialised = true;
  }
  return r;
}
#endif

tflite::MicroInterpreter *asInterpreter(void *p) {
  return static_cast<tflite::MicroInterpreter *>(p);
}

}  // namespace

void standardise(const FeatureVector &features, const float *mean,
                 const float *scale, float *out) {
  for (size_t i = 0; i < VibrationConfig::FEATURE_COUNT; ++i) {
    out[i] = (features.values[i] - mean[i]) / scale[i];
  }
}

AutoencoderRunner::~AutoencoderRunner() { delete asInterpreter(interpreter_); }

bool AutoencoderRunner::begin(const ModelSpec &spec, uint8_t *arena,
                              size_t arenaSize) {
  spec_ = spec;
  const tflite::Model *model = tflite::GetModel(spec.data);
  if (model == nullptr || model->version() != TFLITE_SCHEMA_VERSION) {
    return false;
  }

  interpreter_ = new (std::nothrow)
      tflite::MicroInterpreter(model, resolver(), arena, arenaSize);
  if (interpreter_ == nullptr ||
      asInterpreter(interpreter_)->AllocateTensors() != kTfLiteOk) {
    return false;
  }

  const TfLiteType expected = spec.int8 ? kTfLiteInt8 : kTfLiteFloat32;
  TfLiteTensor *input = asInterpreter(interpreter_)->input(0);
  TfLiteTensor *output = asInterpreter(interpreter_)->output(0);
  ready_ = input != nullptr && output != nullptr && input->type == expected &&
           output->type == expected;
  return ready_;
}

size_t AutoencoderRunner::arenaUsedBytes() const {
  return interpreter_ ? asInterpreter(interpreter_)->arena_used_bytes() : 0;
}

int8_t AutoencoderRunner::rawOutput(size_t index) const {
  if (!ready_ || !spec_.int8) return 0;
  return asInterpreter(interpreter_)->output(0)->data.int8[index];
}

ScoreResult AutoencoderRunner::score(
    const float *standardised) {
  ScoreResult result;
  if (!ready_) return result;
  tflite::MicroInterpreter *interpreter =
      asInterpreter(interpreter_);
  TfLiteTensor *input = interpreter->input(0);
  TfLiteTensor *output = interpreter->output(0);
  constexpr size_t n = VibrationConfig::FEATURE_COUNT;

  // Quantise the features (INT8 model) or copy them (float).
  for (size_t i = 0; i < n; ++i) {
    if (spec_.int8) {
      const float scaled = standardised[i] / spec_.inputScale;
      int32_t q = static_cast<int32_t>(lroundf(scaled)) +
                  spec_.inputZeroPoint;
      q = q < -128 ? -128 : (q > 127 ? 127 : q);
      input->data.int8[i] = static_cast<int8_t>(q);
    } else {
      input->data.f[i] = standardised[i];
    }
  }

  const uint32_t startUs = micros();
  if (interpreter->Invoke() != kTfLiteOk) return result;
  result.inferenceUs = micros() - startUs;

  // Compare the reconstruction with the standardised input.
  float sum = 0.0f;
  float largest = -1.0f;
  for (size_t i = 0; i < n; ++i) {
    float reconstructed;
    if (spec_.int8) {
      const int32_t raw = output->data.int8[i];
      reconstructed = (raw - spec_.outputZeroPoint) *
                      spec_.outputScale;
    } else {
      reconstructed = output->data.f[i];
    }
    const float error = standardised[i] - reconstructed;
    const float squared = error * error;
    sum += squared;
    if (squared > largest) {
      largest = squared;
      result.largestResidual = i;
    }
  }
  result.score = sum / static_cast<float>(n);
  result.valid = true;
  return result;
}
