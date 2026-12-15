"""Experiment 4b: datasheet-based energy estimate for one sensing cycle.

This is an estimate, not a measurement. It combines the timings measured on
the ESP32 (results/device_measurements.json) with typical currents from the
ESP32 and ADXL345 datasheets. The boot energy after each deep-sleep wake-up,
the radio, voltage regulator losses, and battery self-discharge are left out,
so real battery life will be shorter. Measure the current on your own board before relying
on these numbers.
"""

import json

from common import RESULTS

device = json.loads((RESULTS / "device_measurements.json").read_text())

SAMPLE_RATE_HZ = 1600
WINDOW_SAMPLES = 512
CYCLE_S = 60.0                      # one window per minute
BATTERY_MAH = 2000.0

# ESP32 datasheet, power consumption by power mode (typical).
CPU_ACTIVE_MA = {"low": 30.0, "high": 68.0}   # modem-sleep, 240 MHz dual-core, radio off
LIGHT_SLEEP_MA = 0.8
DEEP_SLEEP_MA = 0.010                          # RTC timer and RTC memory
# ADXL345 datasheet: measurement mode at ODR >= 100 Hz, and standby.
ACCEL_ON_MA = 0.140
ACCEL_STANDBY_MA = 0.0001

capture_s = WINDOW_SAMPLES / SAMPLE_RATE_HZ
feature_s = device["feature_us_per_window"] / 1e6


def cycle(inference_us, cpu_ma, sleep_during_capture, idle_ma):
    """Charge per cycle in mA*s, split by activity.

    idle_ma is the ESP32 current between windows: light sleep resumes in
    place, while deep sleep restarts the chip on every wake-up (boot energy
    is not included and must be measured).
    """
    inference_s = inference_us / 1e6
    if sleep_during_capture:
        # CPU wakes only to process samples from the sensor FIFO.
        capture_cpu = feature_s * cpu_ma + (capture_s - feature_s) * LIGHT_SLEEP_MA
    else:
        capture_cpu = capture_s * cpu_ma
    parts = {
        "capture": capture_cpu + capture_s * ACCEL_ON_MA,
        "inference": inference_s * (cpu_ma + ACCEL_STANDBY_MA),
        "sleep": (CYCLE_S - capture_s - inference_s) * (idle_ma + ACCEL_STANDBY_MA),
    }
    total = sum(parts.values())
    average_ma = total / CYCLE_S
    return {
        "charge_mAs": parts,
        "share": {k: v / total for k, v in parts.items()},
        "average_current_mA": average_ma,
        "battery_days": BATTERY_MAH / average_ma / 24.0,
    }


results = {"assumptions": {
    "cycle_s": CYCLE_S, "capture_s": capture_s, "battery_mAh": BATTERY_MAH,
    "cpu_active_mA": CPU_ACTIVE_MA, "light_sleep_mA": LIGHT_SLEEP_MA,
    "deep_sleep_mA": DEEP_SLEEP_MA, "accelerometer_on_mA": ACCEL_ON_MA,
    "feature_us_per_window": device["feature_us_per_window"],
    "excluded": "boot energy after deep sleep, radio, regulator losses, self-discharge"}}
for model in ("deployed_int8", "deployed_float32"):
    inference_us = device["inference_us"][model]
    for idle, idle_ma in (("light_sleep_idle", LIGHT_SLEEP_MA), ("deep_sleep_idle", DEEP_SLEEP_MA)):
        for bound, cpu_ma in CPU_ACTIVE_MA.items():
            for sleepy in (False, True):
                key = (f"{model}|{idle}|cpu_{bound}|"
                       f"{'light_sleep_capture' if sleepy else 'awake_capture'}")
                results[key] = cycle(inference_us, cpu_ma, sleepy, idle_ma)
                r = results[key]
                print(f"{key:70s} avg {r['average_current_mA']:.3f} mA  "
                      f"battery {r['battery_days']:6.0f} days  inference share "
                      f"{r['share']['inference'] * 100:.2f}%  sleep share {r['share']['sleep'] * 100:.1f}%")

(RESULTS / "energy_estimate.json").write_text(json.dumps(results, indent=2))
