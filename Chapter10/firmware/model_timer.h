#pragma once

#include <stddef.h>
#include <stdint.h>

#include "stage_stats.h"

// Times interpreter creation and Invoke() for any model whose
// input is a single row of float or INT8 values.
class ModelTimer {
 public:
  ~ModelTimer() { end(); }

  // Returns false if the model does not start.
  bool begin(const unsigned char *model, uint8_t *arena,
             size_t arenaBytes);
  void end();

  // Fills the input from `row` (quantising for INT8 models) and
  // times Invoke() `runs` times over `rowCount` rows.
  void timeInvoke(const float *rows, size_t rowCount,
                  size_t width, int runs, StageStats &stats);

  size_t arenaUsedBytes() const;

 private:
  void *interpreter_ = nullptr;
};
