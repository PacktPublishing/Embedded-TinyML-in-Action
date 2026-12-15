#include "fault_classifier.h"

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include <math.h>

#include "fault_model_data.h"

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace {

const tflite::Model *gModel = nullptr;
tflite::MicroInterpreter *gInterpreter = nullptr;
TfLiteTensor *gInput = nullptr;
TfLiteTensor *gOutput = nullptr;

tflite::MicroMutableOpResolver<2> gResolver;

}  // namespace

bool FaultClassifier::begin() {
  gModel = tflite::GetModel(FaultModel::MODEL_DATA);
  if (gModel == nullptr || gModel->version() != TFLITE_SCHEMA_VERSION) {
    return false;
  }

  if (gResolver.AddFullyConnected() != kTfLiteOk ||
      gResolver.AddSoftmax() != kTfLiteOk) {
    return false;
  }

  static tflite::MicroInterpreter interpreter(
      gModel, gResolver, tensorArena_, TENSOR_ARENA_SIZE);
  gInterpreter = &interpreter;

  if (gInterpreter->AllocateTensors() != kTfLiteOk) {
    return false;
  }

  gInput = gInterpreter->input(0);
  gOutput = gInterpreter->output(0);
  if (gInput == nullptr || gOutput == nullptr ||
      gInput->type != kTfLiteInt8 || gOutput->type != kTfLiteInt8) {
    return false;
  }

  ready_ = true;
  return true;
}

ClassifierOutput FaultClassifier::run(const WindowFeatureVector &features) {
  ClassifierOutput out;
  if (!ready_) return out;

  // Standardise with the training statistics, then quantise to INT8.
  for (size_t i = 0; i < FaultModel::FEATURE_COUNT; ++i) {
    const float standardised =
        (features.values[i] - FaultModel::FEATURE_MEAN[i]) /
        FaultModel::FEATURE_SCALE[i];
    int32_t q = static_cast<int32_t>(
        lroundf(standardised / FaultModel::INPUT_QUANT_SCALE)) +
        FaultModel::INPUT_ZERO_POINT;
    if (q < -128) q = -128;
    if (q > 127) q = 127;
    gInput->data.int8[i] = static_cast<int8_t>(q);
  }

  const uint32_t startUs = micros();
  if (gInterpreter->Invoke() != kTfLiteOk) return out;
  out.inferenceUs = micros() - startUs;

  // Dequantise the softmax output and pick the most likely condition.
  size_t best = 0;
  for (size_t i = 0; i < FaultModel::CLASS_COUNT; ++i) {
    out.probabilities[i] =
        (static_cast<int32_t>(gOutput->data.int8[i]) -
         FaultModel::OUTPUT_ZERO_POINT) *
        FaultModel::OUTPUT_QUANT_SCALE;
    if (out.probabilities[i] > out.probabilities[best]) best = i;
  }

  out.result.valid = true;
  out.result.condition = static_cast<Condition>(best);
  out.result.confidence = out.probabilities[best];
  return out;
}
