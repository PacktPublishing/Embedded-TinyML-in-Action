# Chapter 12: Designing Resilient Embedded and IoT Systems with TinyML

This folder brings the greenhouse monitor of Chapters 4, 5, 9, 10 and 11 together into one resilient system, and follows it through a simulated year. It:

- adds seasons to the Chapter 4 greenhouse simulator and generates a year of windows: a deployed device, a reference unit that streams its features, and eight fault episodes a week (`tools/season_lab.cpp`)
- compares five ways of keeping the Chapter 5 detector valid through the year: a frozen factory model, weekly recalibration on the device, settings from the server, a model update every four weeks, and updates with weekly recalibration in between (`model/drift_year.py`)
- packages a model update with a manifest (scaler, threshold, range, a known input and its expected score) and works out what it costs to deliver over LoRaWAN class A (`model/export_update.py`, `model/update_delivery.py`)
- runs the resilient firmware on the ESP32: a supervisor with NORMAL, DEGRADED and SAFE states, a weekly threshold calibrator inside a safety envelope, A and B model slots in flash, update checks, a day in shadow before a new model takes over, a fall-back to the factory model at boot, and a health frame instead of a plain heartbeat
- runs a fault-injection campaign of thirteen scenarios on the desktop, with real TensorFlow Lite Micro kernels (`tools/fault_campaign.cpp`)

The Wokwi simulator has no LoRa radio, so, as in Chapter 11, `VirtualLoRaLink` computes each frame's time on air, applies the 1% duty cycle to the device and to the gateway, and prints the frame. The simulated server is part of the sketch: one button sends new settings, another sends model version 2 as 47 downlink fragments, and a switch damages one fragment on the way. The device collects the fragments with one-byte polls, as a class A device must. Model slots live in the `spiffs` data partition and small records in NVS, so press the ESP32's reset button to see the state survive a reset.

## Build

```bash
pio run -e esp32dev
```

## Run in Wokwi

```bash
wokwi-cli --timeout 600000 --scenario scenarios/model_update.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/sensor_dead.yaml .
```

You can also run the build in the Wokwi web simulator: open a new ESP32 project, paste `diagram.json`, and use **Upload Firmware and Start Simulation** with a merged image (bootloader at `0x1000`, partition table at `0x8000`, application at `0x10000`). The serial log of such a run is in `model/results/esp32_wokwi_log.txt`.

## Reproduce the experiments

The experiments use the Chapter 5 model and the Chapter 11 radio model; run Chapter 5 first.

```bash
c++ -O2 -std=gnu++11 -Ifirmware -Itools/host_stub tools/season_lab.cpp \
  firmware/greenhouse_sim.cpp firmware/sample_cleaner.cpp \
  firmware/window_features.cpp -o build/season_lab
./build/season_lab model/season_dataset.csv
cd model
python drift_year.py        # five strategies through a year (about 15 min)
python export_update.py     # model packages for the firmware and tests
python update_delivery.py   # delivery cost over LoRaWAN
python make_figures.py
cd ..
bash tools/build_host.sh    # TensorFlow Lite Micro for the desktop
./build/fault_campaign model/results/fault_campaign.json
```

`drift_year.py` saves the model it trains every four weeks in `model/updates/`; `export_update.py` packages the one trained in early July as version 2.

## Host tests

```bash
c++ -std=gnu++11 -Itools/host_stub -Ifirmware tests/resilience_test.cpp \
  firmware/health_codec.cpp firmware/detection_settings.cpp \
  firmware/model_package.cpp firmware/model_store.cpp \
  firmware/persistent_storage.cpp firmware/threshold_calibrator.cpp \
  -o build/resilience_test
./build/resilience_test
```

## Repository layout

| Path | Contents |
|---|---|
| `firmware/` | Sketch, monitor and supervisor, model store and package format, calibrator, health codec, storage, simulated server, and the Chapter 5 and 11 code it builds on |
| `model/` | Season experiment, update packaging and delivery cost, results, saved updates, and figures |
| `tools/` | Season data generator, fault campaign, desktop build script and stubs |
| `tests/` | Host-side tests |
| `scenarios/` | Wokwi automation scenarios |
