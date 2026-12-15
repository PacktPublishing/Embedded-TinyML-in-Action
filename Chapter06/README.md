# Chapter 6: Training and Optimising a Vibration Anomaly Detector

This project supports Chapter 6 of *Embedded TinyML in Action*. It trains, sizes, quantises, compresses, and validates an **autoencoder** that detects abnormal vibration on a motor-driven pump, then runs the result on an ESP32 with TensorFlow Lite Micro.

## What this project does

A three-axis accelerometer on the motor is sampled at 1,600 Hz. Once a minute the node captures one 512-sample window (0.32 seconds) and:

- computes 16 features while the samples arrive, without buffering the window (RMS, 1x and 2x running-speed amplitudes, kurtosis, and high-frequency energy for each axis, plus the 0.5x amplitude on the vertical axis)
- reconstructs the features with a 16-32-2-32-16 INT8 autoencoder trained only on healthy vibration
- scores the window by its reconstruction error and confirms an anomaly after two consecutive windows above the threshold

At start-up the firmware also measures each model variant on the device (model size, tensor arena, and inference time) and checks that the deployed models reproduce the scores computed in Python.

The motor is simulated by `MotorVibrationSim`: machine-to-machine variation, load and speed changes, low-flow hydraulic turbulence, knocks from nearby equipment, and four mechanical faults (imbalance, misalignment, looseness, and bearing wear) with adjustable severity. The same C++ simulator and feature code generate the training data, run in the host tests, and run on the ESP32.

## Target

- ESP32 DevKit / ESP32-DevKitC
- Arduino framework, TensorFlow Lite Micro (Chirale_TensorFlowLite, pinned commit)
- Serial monitor: 115200 baud
- Wokwi simulation supported

## Simulation controls

A fault is present while its button is held. Faults are injected at severity 0.8.

| Control | Fault |
|---|---|
| Imbalance | Rotor heavy spot: stronger once-per-revolution radial vibration |
| Misalignment | Coupling misalignment: stronger axial vibration, especially at 2x |
| Looseness | Loose mounting foot: half-order component and extra harmonics |
| Bearing wear | Outer-race defect: impacts that ring at high frequency |

A new window is scored every second in the simulation (once a minute on a real node).

## Build with PlatformIO

```bash
pio run -e esp32dev
pio run -e esp32dev_allops
```

The first build registers only the FullyConnected kernel. The second registers every kernel in the library, so the two flash sizes show what an unused-op resolver costs.

## Run in Wokwi

```bash
wokwi-cli --timeout 180000 --scenario scenarios/healthy_operation.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/imbalance.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/misalignment.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/looseness.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/bearing_wear.yaml .
```

Expected start-up output in Wokwi (inference times vary slightly between runs):

```text
Chapter 6 vibration monitor ready.
Op resolver: MicroMutableOpResolver (FullyConnected only)
Streaming feature state: 164 bytes (a buffered window needs 6144 bytes)
Model benchmark (200 runs each):
  deployed INT8     model  4232 bytes, arena  1012 bytes, inference 1752 us
  deployed float32  model  7220 bytes, arena  1120 bytes, inference 1455 us
  64-6 INT8         model  6152 bytes, arena  1044 bytes, inference 3566 us
Parity check (float32): 24/24 scores match, largest relative difference 0.000001: PASS
Deployed model: 16-32-2-32-16 INT8, arena 1012 of 4096 bytes used
Parity check (INT8): 24/24 decisions match, largest score difference 0.0615, 315/384 outputs identical (largest step 8): PASS
Anomaly threshold: 1.3952 (INT8)
Monitoring started.
```

## Host-side regression tests

Run each command from the `Chapter06` folder:

```bash
g++ -std=c++17 tests/motor_vibration_sim_test.cpp firmware/motor_vibration_sim.cpp -I firmware -o motor_vibration_sim_test && ./motor_vibration_sim_test
g++ -std=c++17 tests/vibration_features_test.cpp firmware/vibration_features.cpp -I firmware -o vibration_features_test && ./vibration_features_test
g++ -std=c++17 tests/feature_parity_test.cpp firmware/motor_vibration_sim.cpp firmware/vibration_features.cpp -I firmware -o feature_parity_test && ./feature_parity_test
g++ -std=c++17 tests/fault_signature_test.cpp firmware/motor_vibration_sim.cpp firmware/vibration_features.cpp -I firmware -o fault_signature_test && ./fault_signature_test
g++ -std=c++17 tests/anomaly_decision_test.cpp firmware/anomaly_decision.cpp -I firmware -o anomaly_decision_test && ./anomaly_decision_test
```

Expected result:

```text
PASS: motor vibration simulation determinism, operating range, and level
PASS: streaming features for amplitude, harmonics, kurtosis, and high-frequency energy
PASS: streaming and buffered features agree (largest difference 0.000154018)
PASS: fault signatures for imbalance, misalignment, looseness, and bearing wear
PASS: anomaly decisions with two-window confirmation
```

## Run the sketch on a desktop

`tools/build_tflm_host.sh` builds the same pinned TensorFlow Lite Micro library for your computer (with the same CMSIS-NN kernels the ESP32 uses) and links the sketch against it:

```bash
./tools/build_tflm_host.sh
./run_sketch 10                 # ten healthy windows
./run_sketch 14 26:4:14         # hold "Misalignment" (GPIO 26) from 4 s to 14 s
```

Desktop timings are not meaningful, so they print as 0 µs, and the desktop reports larger arena sizes because its pointers are 64-bit. Use the ESP32 or Wokwi for timing and arena sizes.

## Model workflow and experiments

Build the laboratory tool and generate the data (980 machines, 35,520 windows, plus 40 healthy machines run for a simulated day each):

```bash
g++ -std=c++17 -O2 tools/vibration_lab.cpp firmware/motor_vibration_sim.cpp firmware/vibration_features.cpp -o vibration_lab
./vibration_lab dataset model/window_dataset.csv 6
./vibration_lab soak model/soak_dataset.csv 2027 40 1440
```

Run the experiments from the `model` folder:

```bash
pip install -r requirements.txt
python train_autoencoder.py        # learning curve, threshold percentile, operating-range coverage
python size_sweep.py               # hidden width and bottleneck sweep, three seeds each
python quantise_and_compress.py    # quantisation, pruning, structured pruning, distillation
python export_model_header.py      # firmware/model_data.h and firmware/parity_vectors.h
python make_figures.py             # figures/*.png
```

The measurements from the ESP32 (Wokwi) runs are recorded in `model/results/device_measurements.json`. `python energy_estimate.py` combines them with datasheet currents for the energy estimate in `model/results/energy_estimate.json`.

Results are written to `model/results/`. INT8 models are converted with per-tensor weight scales because the TensorFlow Lite Micro release used here applies one scale per fully connected layer; see `common.py`.

The training and evaluation data come from a simulator and should not be interpreted as field-collected vibration data.
