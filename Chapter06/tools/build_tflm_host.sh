#!/usr/bin/env bash
# Builds TensorFlow Lite Micro (the same pinned library the firmware uses)
# as a desktop static library, then builds the host-side sketch runner.
# Run from the Chapter06 folder.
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
INCLUDES="-I$SRC -I$SRC/third_party/flatbuffers/include -I$SRC/third_party/gemmlowp -I$SRC/third_party/ruy"
find "$SRC/tensorflow" "$SRC/third_party" \( -name '*.cpp' -o -name '*.cc' \) \
  | grep -v -E 'system_setup|debug_log|peripherals|cmsis_nn|microfrontend' \
  | while read -r f; do
      obj="build/tflm/$(echo "$f" | tr '/' '_').o"
      [ -f "$obj" ] || g++ -std=c++17 -O2 $INCLUDES -c "$f" -o "$obj"
    done
rm -f build/libtflm_host.a
ar rcs build/libtflm_host.a build/tflm/*.o

g++ -std=c++17 -O2 -Itools/host_stub -Ifirmware $INCLUDES \
  tools/host_stub/run_sketch.cpp firmware/autoencoder_runner.cpp \
  firmware/anomaly_decision.cpp firmware/motor_vibration_sim.cpp \
  firmware/sim_controls.cpp firmware/vibration_features.cpp \
  build/libtflm_host.a -o run_sketch
echo "Built ./run_sketch"
