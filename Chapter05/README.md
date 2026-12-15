# Chapter 5: Greenhouse Anomaly Detectors

This project supports Chapter 5 of *Embedded TinyML in Action*. It runs four lightweight anomaly detectors on the feature vectors produced by the Chapter 4 greenhouse pipeline and compares them on the same labelled faults, on the ESP32 and on the desktop.

## What this project does

Every five simulated minutes, the Chapter 4 pipeline produces a 13-value feature vector. Four detectors score it:

| Detector | How it decides | Needs fault examples? |
|---|---|---|
| Range threshold | Window mean temperature or humidity outside the normal training range | No |
| Rolling z-score | Window mean more than a set number of standard deviations from an exponentially weighted running mean | No |
| Decision tree | Depth-4 tree (11 leaves) trained on normal and labelled fault windows, exported as C++ code | Yes |
| Autoencoder | 13-32-6-32-13 INT8 network trained on normal windows only; the reconstruction error is the score | No |

Each detector must flag two consecutive windows before it confirms. The monitor raises its alarm when the range threshold or the autoencoder confirms, because together they catch every tested fault type that either one catches, without needing fault examples.

## Faults

The greenhouse is simulated by the Chapter 4 `GreenhouseSim`. Each fault maps to one of the anomaly types from Chapter 3:

| Fault | What happens | Anomaly type |
|---|---|---|
| Vent stuck closed | On a sunny afternoon the air climbs past the controller's 26 C limit | Sustained shift |
| Heater failed | At night the air cools below the 16 C the heater normally holds | Gradual drift |
| Irrigation missed | The humidity rise after the 06:30 and 14:00 waterings does not happen | Contextual |
| Sensor stuck | Both readings freeze at plausible values | Collective |

## Target

- ESP32 DevKit / ESP32-DevKitC
- Arduino framework
- TensorFlow Lite Micro (Chirale_TensorFlowLite, pinned commit)
- Serial monitor: 115200 baud
- Wokwi simulation supported

## Simulation controls

Each fault stays active while its button is held. Each 100 ms sample advances the greenhouse by 30 seconds, so one simulated hour passes every 12 real seconds. The simulation starts at 12:00 on a sunny day.

## Build with PlatformIO

```bash
pio run
```

## Run in Wokwi

```bash
wokwi-cli --timeout 240000 --scenario scenarios/normal_operation.yaml .
wokwi-cli --timeout 240000 --scenario scenarios/vent_stuck.yaml .
wokwi-cli --timeout 240000 --scenario scenarios/heater_failed.yaml .
wokwi-cli --timeout 240000 --scenario scenarios/sensor_stuck.yaml .
```

At start-up the sketch checks the INT8 autoencoder and the decision tree against the results Python produced for 24 test windows, and measures the cost of each detector on the ESP32.

## Reproduce the experiments

```bash
g++ -std=c++17 -O2 -I firmware tools/detector_lab.cpp firmware/greenhouse_sim.cpp firmware/sample_cleaner.cpp firmware/window_features.cpp -o detector_lab
./detector_lab model/window_dataset.csv
cd model
pip install -r requirements.txt
python classic_detectors.py     # range threshold, z-score, decision trees
python train_autoencoder.py     # deployed autoencoder, float32 and INT8
python seed_check.py            # the same design trained with three seeds
python export_firmware.py       # firmware headers
python make_figures.py
```

The dataset labels each window by comparing the faulty greenhouse with a fault-free twin that shares its seed: a window is anomalous when the true climate differs from the twin by more than 1 C or 5 %RH, or the sensor is stuck.

## Host tests

```bash
g++ -std=c++17 tests/detectors_test.cpp firmware/detectors.cpp -I firmware -o detectors_test && ./detectors_test
```

`tools/build_tflm_host.sh` builds the sketch on a desktop with the same TensorFlow Lite Micro kernels the ESP32 uses.

## Repository layout

| Path | Contents |
|---|---|
| `firmware/` | ESP32 sketch, detectors, autoencoder runner, and generated headers. The greenhouse simulator, sample cleaner, and window features are copies of the Chapter 4 files. |
| `model/` | Training, evaluation, export, and figure scripts, results, and the deployed models |
| `tools/` | Dataset generator, desktop sketch runner, and TensorFlow Lite Micro host build |
| `tests/` | Host-side detector tests |
| `scenarios/` | Wokwi automation scenarios |
