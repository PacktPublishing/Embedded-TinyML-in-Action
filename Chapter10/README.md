# Chapter 10: Evaluating Accuracy, Power, and Latency Trade-Offs

This folder evaluates the Chapter 5 greenhouse detectors beyond accuracy. It:

- compares window-level accuracy, recall, and F1 with faults detected, delay to alarm, and false alarms per day
- profiles every stage of the greenhouse monitor on the ESP32 in CPU cycles: a DHT22 read, the feature pipeline, each detector, five autoencoders, rebuilding the interpreter, the CRC-32 check, the CPU frequency, and serial output
- estimates the energy of three designs (always awake, light sleep, deep sleep) from the measured times and datasheet currents
- measures how the sampling period trades detection against battery life
- provides a tool that turns a current recording from a real board into average current and battery life

## Build

```bash
pio run -e esp32dev
```

The build uses the pinned Chirale_TensorFlowLite library and the Adafruit DHT sensor library listed in `platformio.ini`.

## Run in Wokwi

```bash
wokwi-cli --timeout 120000 --scenario scenarios/profile.yaml .
```

You can also run the build in the Wokwi web simulator: open a new ESP32 project, paste `diagram.json`, and use **Upload Firmware and Start Simulation** with a merged image (bootloader at `0x1000`, partition table at `0x8000`, application at `0x10000`). The circuit includes a DHT22 on GPIO 15. The serial log of such a run is in `model/results/esp32_wokwi_log.txt`, and its measurements are in `model/results/device_measurements.json`.

The simulator does not model the CPU frequency: after `setCpuFrequencyMhz()`, inference takes almost the same simulated time while the cycle counter scales with the setting. Measure frequency effects and current on real hardware.

## Reproduce the experiments

The experiments use the Chapter 5 dataset and models; generate the Chapter 5 dataset first (see `Chapter05/README.md`).

```bash
cd model
python metrics_beyond_accuracy.py   # accuracy against episode measures
python energy_model.py              # energy of three designs
python export_firmware.py           # model headers for the profiler
cd ..
c++ -std=c++17 -O2 -I../Chapter05/firmware tools/sampling_lab.cpp \
  ../Chapter05/firmware/greenhouse_sim.cpp \
  ../Chapter05/firmware/sample_cleaner.cpp \
  ../Chapter05/firmware/window_features.cpp -o sampling_lab
mkdir -p model/data
for s in 1 2 4 8; do ./sampling_lab $s model/data/windows_stride$s.csv; done
cd model
python sampling_tradeoff.py         # retrains the autoencoder per period
python make_figures.py
```

`energy_model.py` keeps every assumption in one dictionary. Replace the datasheet values and the assumed deep-sleep boot time with values measured on your own board.

## Measure your own board

Record a few complete wake and sleep cycles with a power analyser, or an INA219 logged by a second board, as a CSV file with `time_s` and `current_mA` columns, then run:

```bash
python tools/integrate_current.py trace.csv 2000
```

`tests/test_integrate_current.py` checks the tool against a synthetic recording whose answer is known.

## Host tests

```bash
c++ -std=gnu++11 -Itools/host_stub -Ifirmware \
  tests/stage_stats_test.cpp firmware/stage_stats.cpp -o stage_stats_test
./stage_stats_test
python tests/test_integrate_current.py
```

## Repository layout

| Path | Contents |
|---|---|
| `firmware/` | Profiling sketch, stage statistics, model timer, generated model headers, and the Chapter 5 pipeline and detectors |
| `model/` | Experiment scripts, results, and figures |
| `tools/` | Sampling-period generator, current integration tool, and desktop stubs |
| `tests/` | Host-side tests |
| `scenarios/` | Wokwi automation scenario |
