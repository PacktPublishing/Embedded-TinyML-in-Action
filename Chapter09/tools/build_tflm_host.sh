#!/usr/bin/env bash
# Builds TensorFlow Lite Micro (the same pinned library the firmware uses)
# as a desktop static library, then builds the host-side sketch runner.
# ARDUINO is defined so the library selects the same CMSIS-NN kernels it
# uses on the ESP32. Run from the Chapter09 folder.
set -euo pipefail

COMMIT=46da2f989205a9216229d38cd3d1c657d79d6781
SRC=.pio/libdeps/esp32dev/Chirale_TensorFlowLite/src
if [ ! -d "$SRC" ]; then
  if [ ! -d build/Chirale_TensorFlowLite ]; then
    git clone -q https://github.com/spaziochirale/Chirale_TensorFlowLite.git build/Chirale_TensorFlowLite
    git -C build/Chirale_TensorFlowLite checkout -q "$COMMIT"
  fi
  SRC=build/Chirale_TensorFlowLite/src
fi

mkdir -p build/tflm
INCLUDES="-I$SRC -I$SRC/third_party/flatbuffers/include -I$SRC/third_party/gemmlowp \
  -I$SRC/third_party/ruy -I$SRC/third_party/cmsis_nn -I$SRC/third_party/cmsis_nn/Include"

echo "Compiling TensorFlow Lite Micro (first run takes a few minutes)..."
find "$SRC/tensorflow" "$SRC/third_party/flatbuffers" "$SRC/third_party/gemmlowp" \
     "$SRC/third_party/ruy" \( -name '*.cpp' -o -name '*.cc' \) \
  | grep -v -E 'system_setup|debug_log|peripherals|microfrontend' \
  | while read -r f; do
      obj="build/tflm/$(echo "$f" | tr '/' '_').o"
      [ -f "$obj" ] || c++ -std=c++17 -O2 -DARDUINO $INCLUDES -c "$f" -o "$obj"
    done
find "$SRC/third_party/cmsis_nn" -name '*.c' | while read -r f; do
  obj="build/tflm/$(echo "$f" | tr '/' '_').o"
  [ -f "$obj" ] || cc -O2 -DARDUINO $INCLUDES -c "$f" -o "$obj"
done
rm -f build/libtflm_host.a
ar rcs build/libtflm_host.a build/tflm/*.o

# gnu++11 matches the ESP32 toolchain, so desktop builds catch
# code that only a newer C++ standard accepts.
HOST="-std=gnu++11 -O2 -DARDUINO -DMODEL_ARENA_BYTES=4096 -DRUN_ARENA_SWEEP=1 -Itools/host_stub -Ifirmware $INCLUDES"
FW="firmware/model_runner.cpp firmware/deployment_checks.cpp"
# The desktop has 64-bit pointers, so its arenas are larger.
c++ $HOST tools/host_stub/run_sketch.cpp $FW firmware/fault_catalogue.cpp \
  firmware/greenhouse_sim.cpp firmware/sample_cleaner.cpp \
  firmware/sim_controls.cpp firmware/window_features.cpp \
  build/libtflm_host.a -o run_sketch
c++ $HOST tests/model_runner_test.cpp $FW build/libtflm_host.a \
  -o model_runner_test
c++ -std=c++17 -O2 -DARDUINO $INCLUDES tools/tflm_scores.cpp \
  tools/host_stub/debug_log.cpp build/libtflm_host.a -o tools/tflm_scores
echo "Built ./run_sketch, ./model_runner_test, and tools/tflm_scores"
