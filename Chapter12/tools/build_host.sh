#!/usr/bin/env bash
# Builds TensorFlow Lite Micro (the same pinned library the firmware uses)
# as a desktop static library, then builds the host-side sketch runner.
# ARDUINO is defined so the library selects the same CMSIS-NN kernels it
# uses on the ESP32. Run from the Chapter12 folder.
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

FIRMWARE="firmware/autoencoder_runner.cpp firmware/detectors.cpp \
  firmware/detection_settings.cpp firmware/event_reporter.cpp \
  firmware/greenhouse_sim.cpp firmware/health_codec.cpp \
  firmware/lora_airtime.cpp firmware/model_package.cpp \
  firmware/model_store.cpp firmware/monitor.cpp \
  firmware/persistent_storage.cpp firmware/radio_link.cpp \
  firmware/report_codec.cpp firmware/sample_cleaner.cpp \
  firmware/sim_server.cpp firmware/threshold_calibrator.cpp \
  firmware/uplink_queue.cpp firmware/window_features.cpp"
FLAGS="-std=c++17 -O2 -DARDUINO -DUSE_ALL_OPS_RESOLVER=0 \
  -DARENA_BYTES_OVERRIDE=4096 -Itools/host_stub -Ifirmware $INCLUDES"

c++ $FLAGS tools/host_stub/run_sketch.cpp firmware/sim_controls.cpp \
  $FIRMWARE build/libtflm_host.a -o build/run_sketch
c++ $FLAGS tools/fault_campaign.cpp $FIRMWARE build/libtflm_host.a \
  -o build/fault_campaign
echo "Built build/run_sketch and build/fault_campaign"
