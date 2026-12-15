# Chapter 4: Greenhouse Data Pipeline

This project supports Chapter 4 of *Embedded TinyML in Action*. It builds the data pipeline that turns raw temperature and humidity readings into compact feature vectors on an ESP32, and measures each design choice the chapter discusses.

## What this project does

A greenhouse node reads a DHT22 temperature and humidity sensor every 30 seconds. For every reading it:

- rejects failed reads (NaN), out-of-range values, and physically implausible jumps, and holds the last valid reading in their place
- stores the cleaned reading as int16 tenths of a unit, which keeps the full 0.1-unit resolution of the DHT22
- adds the reading to a 20-sample (10-minute) sliding window that advances every 10 samples
- updates exact integer running sums so the window features cost the same whatever the window length

At the end of each window it produces 13 features: mean, standard deviation, minimum, maximum, and slope for temperature and humidity, the share of held samples, and the time of day as a sine and cosine pair. Chapter 5 uses these vectors to compare anomaly detectors.

The greenhouse itself is simulated by `GreenhouseSim`: a daily solar cycle, a climate controller with vents (open above 26 C) and a heater (on below 16 C), twice-daily irrigation, and a DHT22 model with 0.1-unit resolution, noise, occasional failed reads, and rare spikes. The same C++ code drives the Wokwi demonstration and the host-side experiments.

## Target

- ESP32 DevKit / ESP32-DevKitC
- Arduino framework
- Serial monitor: 115200 baud
- Wokwi simulation supported

## Simulation controls

Each sensor fault stays active while its button is held.

| Control | Meaning |
|---|---|
| Failed reads | One read in four fails and returns NaN |
| Spikes | 8% of temperature readings jump by 5 to 15 C for one sample |
| Stuck sensor | Both readings freeze at their last values |

Each 200 ms sample advances the greenhouse by 30 seconds, so a 10-minute window fills in four real seconds and a new window follows every two seconds. The simulation starts at 11:00.

## Build with PlatformIO

```bash
pio run
```

## Run in Wokwi

```bash
wokwi-cli --timeout 120000 --scenario scenarios/normal_pipeline.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/failed_reads.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/spikes.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/stuck_sensor.yaml .
```

At start-up the sketch runs one simulated day through the pipeline, reports the cost per sample and per window on the ESP32, and confirms that the incremental features match a full recomputation.

## Host tests

Run from the `Chapter04` folder:

```bash
g++ -std=c++17 tests/sample_cleaner_test.cpp firmware/sample_cleaner.cpp -I firmware -o sample_cleaner_test && ./sample_cleaner_test
g++ -std=c++17 tests/window_features_test.cpp firmware/window_features.cpp firmware/sample_cleaner.cpp firmware/greenhouse_sim.cpp -I firmware -o window_features_test && ./window_features_test
```

## Experiments

`tools/pipeline_lab.cpp` runs the chapter's experiments with the firmware code and writes JSON:

```bash
g++ -std=c++17 -O2 -I firmware tools/pipeline_lab.cpp firmware/window_features.cpp firmware/sample_cleaner.cpp firmware/greenhouse_sim.cpp -o pipeline_lab
./pipeline_lab > analysis/results/pipeline_experiments.json
```

| Experiment | Question |
|---|---|
| Smoothing | How much noise do moving-average and median filters remove, how much do they delay real changes, and what do they do to spikes? |
| Bad samples | What happens to window features when failed reads and spikes are ignored, skipped, held, or checked? |
| Window size | How do memory, slope noise, and the visibility of short events change with window length? |
| Running sums | Do float32 running sums stay accurate over weeks of continuous operation? |
| Formats | How much memory and accuracy do float32, int16, and int8 storage cost? |

`analysis/make_figures.py` draws the chapter's figures from the results.

## Repository layout

| Path | Contents |
|---|---|
| `firmware/` | ESP32 sketch, greenhouse simulator, sample cleaner, window features |
| `tests/` | Host-side regression tests |
| `tools/` | Experiment runner and a desktop stand-in for the Arduino core |
| `scenarios/` | Wokwi automation scenarios |
| `analysis/` | Experiment results and figure script |
