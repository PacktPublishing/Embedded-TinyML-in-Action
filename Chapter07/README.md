# Chapter 7: Cold-Room Sensor Fault and Anomaly Monitor

This project supports Chapter 7 of *Embedded TinyML in Action*. It implements a refrigerated storage monitor that separates **sensor faults** from genuine **environmental anomalies** using two temperature probes, immediate probe rules, an INT8 TinyML classifier, and a confirmation-based decision layer.

## What this project does

An ESP32 samples two temperature probes. Every 30 samples (one five-minute observation window) it:

- applies immediate rules to each probe (disconnection, implausible jumps, stuck readings)
- reduces the window to seven features (invalid fraction, probe disagreement, disagreement spread, temperature trend, largest step, activity ratio, and level above the setpoint)
- classifies the window as normal, sensor fault, or environmental anomaly with a 291-parameter INT8 model
- confirms model-only conclusions over two consecutive windows before requesting maintenance or raising an alert
- tracks the normal probe-offset baseline with gated updates

The cold room itself is simulated by `ColdRoomSim`, a time-compressed thermal model with compressor cycling, defrost cycles, and door openings. The same C++ code drives the Wokwi demonstration, generates the training data, and runs the host-side experiments, so the model is trained on exactly what the firmware sees.

## Target

- ESP32 DevKit / ESP32-DevKitC
- Arduino framework
- Serial monitor: 115200 baud
- Wokwi simulation supported

## Simulation controls

Each condition stays active while its button is held. Probe faults are applied to probe B.

| Control | Meaning |
|---|---|
| Cooling failure | Compressor stops cooling (environmental anomaly) |
| Door open | Door held open (environmental anomaly) |
| Probe B stuck | Probe B freezes at its last reading |
| Probe B spikes | Probe B produces occasional large single-sample errors |
| Probe B drift | Probe B gains a growing offset of 0.03 C per sample |
| Probe B disconnect | Probe B returns the -127 C disconnected value |

Each 200 ms sample advances the simulated cold room by 10 seconds, so one observation window completes every six real seconds. The first five windows settle the simulation and commission the probe offset.

## Build with PlatformIO

```bash
pio run
```

## Run in Wokwi

The repository includes `diagram.json`, `wokwi.toml`, and five automated scenarios in `scenarios/`:

```bash
wokwi-cli --timeout 180000 --scenario scenarios/normal_operation.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/cooling_failure.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/stuck_probe.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/disconnected_probe.yaml .
wokwi-cli --timeout 180000 --scenario scenarios/drifting_probe.yaml .
```

Expected startup output:

```text
Chapter 7 cold-room monitor ready.
TinyML classifier: ready
Observation window: 30 samples (5 cold-room minutes)
Commissioning probe offset...
Commissioning complete. Probe offset: -0.33 C
```

## Host-side regression tests

The detection logic is independent of Arduino. Run each command from the `Chapter07` folder:

```bash
g++ -std=c++17 tests/probe_rules_test.cpp firmware/probe_rules.cpp -I firmware -o probe_rules_test && ./probe_rules_test
g++ -std=c++17 tests/window_features_test.cpp firmware/window_features.cpp -I firmware -o window_features_test && ./window_features_test
g++ -std=c++17 tests/baseline_tracker_test.cpp firmware/baseline_tracker.cpp -I firmware -o baseline_tracker_test && ./baseline_tracker_test
g++ -std=c++17 tests/detection_decision_test.cpp firmware/detection_decision.cpp -I firmware -o detection_decision_test && ./detection_decision_test
g++ -std=c++17 tests/cold_room_sim_test.cpp firmware/cold_room_sim.cpp -I firmware -o cold_room_sim_test && ./cold_room_sim_test
```

Expected result:

```text
PASS: probe rules for spikes, disconnection, and stuck readings
PASS: window features for healthy, stuck, and invalid probe data
PASS: commissioning baseline and gated offset tracking
PASS: rule-first decisions with persistence confirmation
PASS: cold-room simulation determinism, control band, and fault injection
```

## Model workflow and experiments

Build the host-side laboratory tool, which uses the same simulator, rules, features, and decision code as the firmware:

```bash
g++ -std=c++17 -O2 tools/cold_room_lab.cpp firmware/cold_room_sim.cpp firmware/probe_rules.cpp \
    firmware/window_features.cpp firmware/baseline_tracker.cpp firmware/detection_decision.cpp \
    -o cold_room_lab
```

Generate the labelled window dataset (4,000 simulated episodes):

```bash
./cold_room_lab dataset model/window_dataset.csv 4000 7
```

Train, quantise, and export the classifier:

```bash
pip install -r model/requirements.txt
python model/train_fault_classifier.py
python model/export_model_header.py
```

Run the closed-loop experiments that compare threshold alarms, rules, the classifier, and the full hybrid pipeline:

```bash
./cold_room_lab evaluate model/float_model.txt model/evaluation_results.json 2026
```

The training and evaluation data are generated by a simulator and should not be interpreted as field-collected cold-room data.

## Results

The INT8 model occupies 2,896 bytes. On held-out test windows it reaches 99.87% accuracy, agreeing with the float model on 99.91% of windows. It is converted with per-tensor dense-layer weights to match the TensorFlow Lite Micro release used by the firmware (see `model/train_fault_classifier.py`).

Closed-loop detection over 50 simulated episodes per scenario (detected / wrong cause / missed, and median time to a confirmed result):

| Scenario | 8 C threshold alarm | Rules + threshold | Hybrid with confirmation |
|---|---|---|---|
| Cooling failure | 50 / 0 / 0, 15 min | 50 / 0 / 0, 15 min | 50 / 0 / 0, 10 min |
| Door left open | 50 / 0 / 0, 15 min | 50 / 0 / 0, 15 min | 50 / 0 / 0, 10 min |
| Stuck probe | 0 / 0 / 50 | 50 / 0 / 0, 5 min | 50 / 0 / 0, 5 min |
| Drifting probe | 0 / 33 / 17 | 0 / 33 / 17 | 50 / 0 / 0, 10 min |
| Disconnected probe | 0 / 0 / 50 | 50 / 0 / 0, 5 min | 50 / 0 / 0, 5 min |

Over 30 simulated days of normal operation, confirmation removes the classifier's occasional false alarms (0.07 per day without confirmation, 0.00 with it). A 6 C threshold raises 0.13 false alarms per day, mostly during defrost cycles.

The drift study shows the commissioning trade-off: a fixed probe-offset baseline raises 5.93 false alarms per day when the offset changes legitimately by 1 C per day, while a tracked baseline raises none but absorbs a very slow probe drift of 0.0003 C per sample. Slow drift of that kind needs periodic checks against a reference thermometer.

## Desktop sketch check

`tools/host_stub/` compiles the unchanged sketch on a desktop with a small Arduino stand-in and the float model, so scenario timing and serial output can be checked without hardware.
