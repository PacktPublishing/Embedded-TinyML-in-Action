// Runs a .tflite model through TensorFlow Lite Micro on a
// desktop, built with the same kernels the ESP32 uses
// (CMSIS-NN), and writes the reconstruction score or the raw
// outputs for every input row.
//   tflm_scores <model.tflite> <rows.f32> <features> <out.txt>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

#include "tensorflow/lite/micro/all_ops_resolver.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/schema/schema_generated.h"

int main(int argc, char **argv) {
  if (argc != 5) return 2;
  std::ifstream mf(argv[1], std::ios::binary);
  std::vector<unsigned char> raw(
      (std::istreambuf_iterator<char>(mf)), {});
  // Flatbuffers must be aligned, as in the firmware.
  alignas(16) static unsigned char model[65536];
  std::copy(raw.begin(), raw.end(), model);
  std::ifstream rf(argv[2], std::ios::binary);
  rf.seekg(0, std::ios::end);
  const size_t bytes = rf.tellg();
  rf.seekg(0);
  std::vector<float> rows(bytes / 4);
  rf.read(reinterpret_cast<char *>(rows.data()), bytes);
  const int n = std::atoi(argv[3]);

  static tflite::AllOpsResolver resolver;
  alignas(16) static uint8_t arena[64 * 1024];
  tflite::MicroInterpreter it(tflite::GetModel(model), resolver,
                              arena, sizeof(arena));
  if (it.AllocateTensors() != kTfLiteOk) {
    std::printf("ALLOCATE_FAILED\n");
    return 1;
  }
  TfLiteTensor *in = it.input(0);
  TfLiteTensor *out = it.output(0);
  FILE *o = std::fopen(argv[4], "w");
  for (size_t k = 0; k < rows.size() / n; ++k) {
    const float *x = &rows[k * n];
    for (int i = 0; i < n; ++i) {
      if (in->type == kTfLiteInt8) {
        float q = std::round(x[i] / in->params.scale) +
                  in->params.zero_point;
        q = q < -128 ? -128 : (q > 127 ? 127 : q);
        in->data.int8[i] = static_cast<int8_t>(q);
      } else {
        in->data.f[i] = x[i];
      }
    }
    if (it.Invoke() != kTfLiteOk) {
      std::printf("INVOKE_FAILED at row %zu\n", k);
      return 1;
    }
    const int outs = out->dims->data[out->dims->size - 1];
    double s = 0;
    for (int i = 0; i < outs; ++i) {
      const float y =
          out->type == kTfLiteInt8
              ? (out->data.int8[i] - out->params.zero_point) *
                    out->params.scale
              : out->data.f[i];
      if (outs == n) {
        s += (x[i] - y) * (x[i] - y);
      } else {
        std::fprintf(o, i ? " %.6f" : "%.6f", y);
      }
    }
    if (outs == n) std::fprintf(o, "%.7f", s / n);
    std::fprintf(o, "\n");
  }
  std::fclose(o);
  std::printf("OK arena_used %zu\n", it.arena_used_bytes());
  return 0;
}
