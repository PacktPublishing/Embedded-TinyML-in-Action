# Chapter 8: Behavior-Aware Tamper Monitoring Node

This project supports Sections 8.3 through 8.5 of *Embedded TinyML in Action*.
It implements a complete hybrid behavior-monitoring pipeline for a cabinet-mounted ESP32 node, combining runtime telemetry, immediate tamper checks, TinyML anomaly inference, operating context, severity decisions, and event evidence.

## What this project does

The firmware collects and summarizes:

- enclosure state and transitions
- maintenance mode
- dynamic movement from an MPU6050
- peripheral-health checks
- packet activity
- ESP32 reset reason and persistent boot count
- main-loop execution time
- simulated battery voltage

Every five seconds it creates and prints one `BehaviorSnapshot`. The observation state is then cleared so the next window is independent.

The project includes a direct-check engine for conditions that should not wait for TinyML inference. It detects an enclosure opening outside authorized maintenance and persistent peripheral unavailability. A lightweight TinyML autoencoder evaluates weaker combinations of behavior, while the context and severity layer determines whether an event should be recorded, reported, restricted, or escalated.

## Target

- ESP32 DevKit / ESP32-DevKitC
- Arduino framework
- Serial monitor: 115200 baud
- Wokwi simulation supported

## Simulation controls

| Control | Meaning |
|---|---|
| Enclosure switch | LOW = closed, HIGH = open |
| Maintenance switch | LOW = normal operation, HIGH = maintenance mode |
| Peripheral-fault switch | LOW = MPU6050 responds normally, HIGH = inject failed peripheral checks |
| Communication-burst switch | LOW = one packet per second, HIGH = one packet every 200 ms |
| MPU6050 | Adjust acceleration to create movement |
| Potentiometer | Maps from 3.30 V to 4.20 V equivalent battery voltage |

The peripheral-fault and communication-burst switches are simulation controls. In a physical deployment, peripheral health comes from the real interface and `monitor.notePacketSent()` is called after actual successful transmissions.

## Build with PlatformIO

```bash
pio run
```

The project pins PlatformIO's ESP32 platform and the Adafruit MPU6050 library in `platformio.ini` for reproducible builds.

## Run in Wokwi

The repository includes `diagram.json` and `wokwi.toml`. After building the firmware, start the simulator with the Wokwi VS Code extension or Wokwi CLI.

Expected startup output:

```text
Chapter 8 behavior-monitoring node ready.
Observation window: 5 seconds
```

Every five seconds the serial monitor prints a snapshot.

## Host-side regression tests

The detection logic is independent of Arduino, so five regression tests run with a normal C++17 compiler. Run each command from the `Chapter08` folder:

```bash
g++ -std=c++17 tests/behavior_accumulator_test.cpp firmware/behavior_accumulator.cpp -I firmware -o accumulator_test && ./accumulator_test
g++ -std=c++17 tests/behavior_features_test.cpp firmware/behavior_features.cpp -I firmware -o features_test && ./features_test
g++ -std=c++17 tests/direct_checks_test.cpp firmware/direct_checks.cpp -I firmware -o direct_checks_test && ./direct_checks_test
g++ -std=c++17 tests/event_decision_test.cpp firmware/event_decision.cpp -I firmware -o event_decision_test && ./event_decision_test
g++ -std=c++17 tests/event_record_test.cpp firmware/event_record.cpp -I firmware -o event_record_test && ./event_record_test
```

Expected result:

```text
PASS: behavior accumulator normal and disturbance windows
PASS: behavior feature construction and baseline ratios
PASS: direct tamper checks and maintenance context
PASS: context-aware event severity decisions
PASS: tamper event evidence record construction
```

## Optional physical deployment note

The physical battery input requires an appropriate voltage divider and calibration for the selected battery. The values in `config.h` are explicit defaults, not universal hardware constants. Do not connect a battery voltage above the ESP32 ADC input limit directly to GPIO34.


## Direct tamper checks

Direct checks operate on raw telemetry every 100 ms rather than waiting for the five-second observation window.

The current rules are:

- enclosure open while maintenance mode is inactive
- peripheral unavailable for five consecutive checks

Opening the enclosure during authorized maintenance does not trigger the enclosure rule. If maintenance ends while the enclosure remains open, the direct alert is raised immediately.

The five-check peripheral threshold corresponds to approximately 500 ms at the current sampling interval. It is a demonstration threshold and should be tuned for the deployed hardware and application.

The automated Wokwi scenario is available at `scenarios/direct_checks.yaml`.

It verifies unauthorized enclosure access, authorized maintenance context, persistent peripheral failure, and recovery.


## TinyML behavior inference

The Chapter 8 project combines immediate tamper checks with a lightweight TinyML anomaly detector.

The direct-check path evaluates clear conditions such as an enclosure opening outside maintenance mode and sustained peripheral communication loss. These checks operate directly on telemetry and do not wait for the observation window.

The TinyML path evaluates weaker combinations of behavior over each five-second observation window. Seven compact features are used:

- peak dynamic movement
- mean loop-time ratio
- maximum loop-time ratio
- packet-count ratio
- peripheral failure fraction
- battery-voltage drop
- enclosure transitions

A small 7-5-3-5-7 autoencoder is trained using controlled synthetic normal behavior. Reconstruction error is used as the anomaly measure. The training and evaluation data are teaching datasets and should not be interpreted as field-collected tamper data.

The final model is fully INT8 quantized, with one weight scale per layer so that the ESP32 kernels reproduce the Python scores, and occupies approximately 2.9 KB (2,968 bytes). In the controlled evaluation dataset, the quantized model produced a 0.533% normal false-positive rate and detected 99.467% of the generated weak-abnormal windows.

Wokwi validation demonstrates both branches of the hybrid design. Clear disturbances trigger the direct checks immediately, while a weaker movement-plus-communication pattern is classified as abnormal by TinyML without triggering either direct rule.

The TinyML-enabled ESP32 build uses approximately 30,856 bytes of RAM and 356,741 bytes of flash. Observed Wokwi inference latency was approximately 349-408 microseconds per five-second observation window.

The Wokwi commissioning baseline is specific to the simulation. Physical deployments must establish their own baseline during authorized commissioning.

### Model workflow

Generate the controlled datasets:

```bash
python model/generate_behavior_data.py
python model/generate_calibration_data.py
```

Train the autoencoder:

```bash
python model/train_behavior_model.py
```

Convert and validate the INT8 model:

```bash
python model/convert_behavior_model.py
```

Generate the embedded model header:

```bash
python model/export_model_header.py
```

The complete Chapter 8 implementation is validated using host-side unit tests, an ESP32-target PlatformIO build, and reproducible automated Wokwi scenarios. Physical deployment is optional and requires device-specific commissioning and baseline calibration.

## Final Chapter 8 validation

The final software build uses 30,856 bytes of RAM (9.4%) and 356,741 bytes of flash (27.2%) on the ESP32 Dev Module target.

Five host-side regression tests pass: behavior accumulation, direct tamper checks, feature construction, context-aware severity decisions, and tamper-event evidence construction.

The final Wokwi validation matrix covers the complete hybrid pipeline:

| Scenario | Direct evidence | TinyML | Severity | Event record |
| --- | --- | --- | --- | --- |
| Normal operation | No | Normal | None | No |
| Weak combined behavior | No | Abnormal | Medium | Yes |
| Authorized maintenance anomaly | No | Abnormal | Low | Yes |
| Combined disturbance | Yes | Abnormal | Critical | Yes |

The direct-check scenario also verifies immediate enclosure and persistent peripheral-loss alerts, including proper clearing when conditions return to normal.

The High severity path is unit-tested for the case where a direct tamper condition exists without TinyML corroboration. In the current Wokwi enclosure-opening case, TinyML also detects the behavior, so the live result correctly escalates to Critical rather than High.

For this book implementation, the final validation consists of host-side unit tests, a successful ESP32-target build, and automated Wokwi scenarios covering normal operation, direct tamper conditions, weak TinyML anomalies, maintenance context, and combined disturbances. These results validate the software behavior and reproducibility of the example. Readers who deploy the design on physical hardware should establish device-specific timing, sensor, and battery baselines during commissioning.
