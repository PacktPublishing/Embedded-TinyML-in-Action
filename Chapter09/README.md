# Chapter 9: Deploying TinyML Models

This project supports Chapter 9 of *Embedded TinyML in Action*. It deploys models trained earlier in the book on an ESP32 and shows how to prepare, integrate, size, verify, and debug them.

## What this project does

The firmware deploys two models side by side:

- the greenhouse autoencoder from Chapter 5, which runs the live greenhouse monitor
- the device behaviour autoencoder from Chapter 8, resident beside it

Each model is described by a **manifest**, generated together with the model bytes, that records its checksum, interface, quantisation, feature scaling, and threshold. `ModelRunner::begin()` checks the deployment before any inference runs and reports each problem with its own status:

| Status | Meaning |
|---|---|
| `CHECKSUM MISMATCH` | The model bytes differ from the manifest (for example, a stale header) |
| `SCHEMA MISMATCH` | The model was built for a different TensorFlow Lite schema |
| `MISSING OPERATOR` | The operator resolver lacks an operator the model uses (the name is reported) |
| `ARENA TOO SMALL` | The tensors do not fit in the tensor arena |
| `INTERFACE MISMATCH` | The input or output shape or type differs from the manifest |
| `QUANTISATION MISMATCH` | A scale or zero point differs from the manifest |

At start-up, the diagnostic build also:

- finds the smallest arena each model needs on the target
- times the first and later inferences
- compares the device's outputs and decisions with Python's on stored test windows (parity)
- measures the cost of re-creating an interpreter
- runs a catalogue of eight deliberately broken deployments and reports which check catches each one

It then runs the Chapter 5 greenhouse monitor (range threshold plus autoencoder) with the same simulation controls.

## Build variants

| Environment | Contents |
|---|---|
| `esp32dev` | Both models, start-up checks, arena sweep, fault catalogue (used by the Wokwi scenarios) |
| `esp32dev_single` | Greenhouse model only |
| `esp32dev_two_models` | Both models |
| `esp32dev_allops` | Greenhouse model only, with every TensorFlow Lite Micro kernel registered |

```bash
pio run -e esp32dev
pio run -e esp32dev_single -e esp32dev_two_models -e esp32dev_allops
```

## Run in Wokwi

```bash
wokwi-cli --timeout 120000 --scenario scenarios/deployment_checks.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/fault_catalogue.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/sensor_stuck.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/vent_stuck.yaml .
```

You can also run the diagnostic build in the Wokwi web simulator: open a new ESP32 project, paste `diagram.json`, and use **Upload Firmware and Start Simulation** with a merged image (bootloader at `0x1000`, partition table at `0x8000`, application at `0x10000`). The serial log from that run is in `model/results/esp32_wokwi_log.txt`, and the measurements it produced are in `model/results/device_measurements.json`.

## Reproduce the experiments

The experiments use the Chapter 5 dataset and models; generate the Chapter 5 dataset first (see `Chapter05/README.md`).

```bash
tools/build_tflm_host.sh        # desktop TensorFlow Lite Micro with the ESP32 kernels
cd model
python conversion_options.py    # four ways to convert the greenhouse model
python operator_inventory.py    # operators used by every model in the book
python export_firmware.py       # model headers, manifests, parity windows
```

`tools/tflm_scores` runs any `.tflite` file through TensorFlow Lite Micro on the desktop with the same kernels the ESP32 uses, so a conversion can be checked against Python before it reaches the device.

## Host tests

```bash
tools/build_tflm_host.sh
./model_runner_test
```

## Repository layout

| Path | Contents |
|---|---|
| `firmware/` | Sketch, model runner, deployment checks, fault catalogue, generated model headers and manifests, and the greenhouse pipeline copied from Chapter 5 |
| `model/` | Conversion, inventory, export, and figure scripts, with their results and figures |
| `tools/` | Desktop TensorFlow Lite Micro build, sketch runner, and scoring tool |
| `tests/` | Host-side runner test |
| `scenarios/` | Wokwi automation scenarios |
