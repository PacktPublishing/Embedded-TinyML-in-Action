#include "model_timer.h"

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include <math.h>
#include <new>

#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

namespace {

tflite::MicroMutableOpResolver<1> &resolver() {
  static tflite::MicroMutableOpResolver<1> r;
  static bool ready = false;
  if (!ready) {
    r.AddFullyConnected();
    ready = true;
  }
  return r;
}

tflite::MicroInterpreter *asInterpreter(void *p) {
  return static_cast<tflite::MicroInterpreter *>(p);
}

}  // namespace

bool ModelTimer::begin(const unsigned char *model,
                       uint8_t *arena, size_t arenaBytes) {
  end();
  auto *it = new (std::nothrow) tflite::MicroInterpreter(
      tflite::GetModel(model), resolver(), arena, arenaBytes);
  if (it == nullptr || it->AllocateTensors() != kTfLiteOk) {
    delete it;
    return false;
  }
  interpreter_ = it;
  return true;
}

void ModelTimer::end() {
  delete asInterpreter(interpreter_);
  interpreter_ = nullptr;
}

size_t ModelTimer::arenaUsedBytes() const {
  return interpreter_
             ? asInterpreter(interpreter_)->arena_used_bytes()
             : 0;
}

void ModelTimer::timeInvoke(const float *rows, size_t rowCount,
                            size_t width, int runs,
                            StageStats &stats) {
  stats.clear();
  if (interpreter_ == nullptr) return;
  tflite::MicroInterpreter *it = asInterpreter(interpreter_);
  TfLiteTensor *in = it->input(0);
  for (int r = 0; r < runs; ++r) {
    const float *x = rows + (r % rowCount) * width;
    for (size_t i = 0; i < width; ++i) {
      if (in->type == kTfLiteInt8) {
        int32_t q = static_cast<int32_t>(
                        lroundf(x[i] / in->params.scale)) +
                    in->params.zero_point;
        q = q < -128 ? -128 : (q > 127 ? 127 : q);
        in->data.int8[i] = static_cast<int8_t>(q);
      } else {
        in->data.f[i] = x[i];
      }
    }
    const uint32_t start = cycleCount();
    it->Invoke();
    stats.add(cycleCount() - start);
  }
  stats.finish();
}
