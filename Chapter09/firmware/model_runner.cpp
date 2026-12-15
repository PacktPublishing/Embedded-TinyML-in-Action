#include "model_runner.h"

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include <math.h>
#include <new>

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "tensorflow/lite/schema/schema_utils.h"

namespace {

tflite::MicroInterpreter *asInterpreter(void *p) {
  return static_cast<tflite::MicroInterpreter *>(p);
}

bool sameScale(float a, float b) {
  return fabsf(a - b) <= 1e-6f * fabsf(b);
}

}  // namespace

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

const char *statusName(RunnerStatus status) {
  switch (status) {
    case RunnerStatus::Ok: return "OK";
    case RunnerStatus::ChecksumMismatch:
      return "CHECKSUM MISMATCH";
    case RunnerStatus::SchemaMismatch: return "SCHEMA MISMATCH";
    case RunnerStatus::MissingOperator:
      return "MISSING OPERATOR";
    case RunnerStatus::ArenaTooSmall: return "ARENA TOO SMALL";
    case RunnerStatus::InterfaceMismatch:
      return "INTERFACE MISMATCH";
    case RunnerStatus::QuantisationMismatch:
      return "QUANTISATION MISMATCH";
  }
  return "UNKNOWN";
}

RunnerStatus ModelRunner::begin(
    const ModelManifest &m,
    const tflite::MicroOpResolver &resolver, uint8_t *arena,
    size_t arenaBytes) {
  end();
  manifest_ = m;
  missingOp_ = "";

  // 1. The bytes are the ones the manifest describes.
  if (crc32(m.data, m.length) != m.crc32) {
    return RunnerStatus::ChecksumMismatch;
  }

  // 2. The model was built for this runtime's schema.
  const tflite::Model *model = tflite::GetModel(m.data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    return RunnerStatus::SchemaMismatch;
  }

  // 3. Every operator the model uses is registered.
  const auto *codes = model->operator_codes();
  for (size_t i = 0; codes != nullptr && i < codes->size();
       ++i) {
    const tflite::BuiltinOperator op =
        tflite::GetBuiltinCode(codes->Get(i));
    if (resolver.FindOp(op) == nullptr) {
      missingOp_ = tflite::EnumNameBuiltinOperator(op);
      return RunnerStatus::MissingOperator;
    }
  }

  // 4. The tensors fit in the arena.
  auto *interpreter =
      new (std::nothrow) tflite::MicroInterpreter(
          model, resolver, arena, arenaBytes);
  if (interpreter == nullptr ||
      interpreter->AllocateTensors() != kTfLiteOk) {
    delete interpreter;
    return RunnerStatus::ArenaTooSmall;
  }
  interpreter_ = interpreter;

  // 5. The interface and quantisation match the manifest.
  const TfLiteTensor *in = interpreter->input(0);
  const TfLiteTensor *out = interpreter->output(0);
  if (in->type != kTfLiteInt8 || out->type != kTfLiteInt8 ||
      in->dims->data[in->dims->size - 1] != m.inputs ||
      out->dims->data[out->dims->size - 1] != m.outputs) {
    end();
    return RunnerStatus::InterfaceMismatch;
  }
  if (!sameScale(in->params.scale, m.inputScale) ||
      in->params.zero_point != m.inputZeroPoint ||
      !sameScale(out->params.scale, m.outputScale) ||
      out->params.zero_point != m.outputZeroPoint) {
    end();
    return RunnerStatus::QuantisationMismatch;
  }
  return RunnerStatus::Ok;
}

void ModelRunner::end() {
  delete asInterpreter(interpreter_);
  interpreter_ = nullptr;
}

size_t ModelRunner::arenaUsedBytes() const {
  return interpreter_
             ? asInterpreter(interpreter_)->arena_used_bytes()
             : 0;
}

int8_t ModelRunner::rawOutput(size_t index) const {
  if (interpreter_ == nullptr) return 0;
  return asInterpreter(interpreter_)
      ->output(0)
      ->data.int8[index];
}

ModelOutput ModelRunner::score(const float *rawFeatures) {
  float x[32];
  for (size_t i = 0; i < manifest_.inputs; ++i) {
    x[i] = (rawFeatures[i] - manifest_.featureMean[i]) /
           manifest_.featureScale[i];
  }
  return scoreStandardised(x);
}

ModelOutput ModelRunner::scoreStandardised(const float *x) {
  ModelOutput result;
  if (interpreter_ == nullptr) return result;
  tflite::MicroInterpreter *it = asInterpreter(interpreter_);
  TfLiteTensor *in = it->input(0);
  for (size_t i = 0; i < manifest_.inputs; ++i) {
    int32_t q = static_cast<int32_t>(
                    lroundf(x[i] / manifest_.inputScale)) +
                manifest_.inputZeroPoint;
    q = q < -128 ? -128 : (q > 127 ? 127 : q);
    in->data.int8[i] = static_cast<int8_t>(q);
  }
  const uint32_t start = micros();
  if (it->Invoke() != kTfLiteOk) return result;
  result.inferenceUs = micros() - start;

  // Reconstruction error for autoencoders (outputs == inputs).
  const TfLiteTensor *out = it->output(0);
  float sum = 0.0f;
  for (size_t i = 0; i < manifest_.outputs; ++i) {
    const float y =
        (out->data.int8[i] - manifest_.outputZeroPoint) *
        manifest_.outputScale;
    const float e = i < manifest_.inputs ? x[i] - y : 0.0f;
    sum += e * e;
  }
  result.score = sum / manifest_.outputs;
  result.valid = true;
  return result;
}
