"""Experiment 3: an energy model of the greenhouse monitor.

This is an estimate, not a measurement. It multiplies the time each
stage takes on the ESP32 (results/device_measurements.json, measured in
the Wokwi simulator) by typical currents from the ESP32 and DHT22
datasheets, for three designs and four sampling periods. Every
assumption is in ASSUMPTIONS and is written to results/energy.json, so
each one can be replaced with a value measured on your own board.

Left out: voltage regulator and USB-serial chip losses (large on
development boards), battery self-discharge, and temperature effects.
"""

from common import RESULTS, save_json

import json

DEVICE = json.loads((RESULTS / "device_measurements.json").read_text())

ASSUMPTIONS = {
    "supply_v": 3.3,
    "battery_mah": 2000.0,
    # ESP32 datasheet, power consumption by power mode: CPU at
    # 240 MHz with the radio off, typical range.
    "cpu_active_ma": {"low": 30.0, "high": 68.0},
    "light_sleep_ma": 0.8,
    "deep_sleep_ma": 0.010,         # RTC timer and RTC memory on
    # DHT22 datasheet: measuring and standby current (maximum).
    "dht22_measuring_ma": 1.5,
    "dht22_standby_ma": 0.050,
    # Not in either datasheet, so stated as a range: the time the
    # ESP32 spends awake booting after each deep-sleep wake-up.
    "deep_sleep_boot_ms": {"short": 100.0, "long": 300.0},
    "light_sleep_wake_ms": 1.0,
    "readings_per_window": 10,      # a window every 10 readings
}

A = ASSUMPTIONS
R = DEVICE["per_reading_us"]
W = DEVICE["per_window_us"]

READING_S = (R["dht22_read"] + R["clean_batch"] +
             R["add_to_window_median"]) / 1e6
WINDOW_S = (W["features_median"] +
            sum(W["decision_in_monitor"]) / 2) / 1e6
INTERPRETER_S = DEVICE["create_interpreter_us"] / 1e6
SERIAL_S = DEVICE["serial"]["flush_us"] / 1e6


def day(sample_s, design, cpu, boot="short", log_serial=False):
    """Charge per day in mA*s, split into parts."""
    readings = 86400.0 / sample_s
    windows = readings / A["readings_per_window"]
    i_cpu = A["cpu_active_ma"][cpu]
    awake_reading = READING_S
    awake_window = WINDOW_S + (SERIAL_S if log_serial else 0.0)
    wake = 0.0
    if design == "light_sleep":
        wake = A["light_sleep_wake_ms"] / 1000
        floor_ma = A["light_sleep_ma"]
    elif design == "deep_sleep":
        wake = A["deep_sleep_boot_ms"][boot] / 1000
        # RAM is lost: the interpreter is rebuilt every window.
        awake_window += INTERPRETER_S
        floor_ma = A["deep_sleep_ma"]
    else:                            # always awake
        floor_ma = i_cpu

    parts = {
        "wake_up": readings * wake * i_cpu,
        "sensor_and_pipeline": readings * awake_reading * i_cpu,
        "window_and_decision": windows * awake_window * i_cpu,
        "dht22": (readings * awake_reading *
                  A["dht22_measuring_ma"] +
                  86400.0 * A["dht22_standby_ma"]),
    }
    awake_s = (readings * (wake + awake_reading) +
               windows * awake_window)
    if design == "always_awake":
        parts["idle"] = (86400.0 - awake_s) * i_cpu
    else:
        parts["sleep"] = (86400.0 - awake_s) * floor_ma
    total = sum(parts.values())
    avg_ma = total / 86400.0
    invoke_s = DEVICE["invoke_us"]["greenhouse_int8"] / 1e6
    inference_share = windows * invoke_s * i_cpu / total
    return {
        "charge_mAs_per_day": parts,
        "average_current_mA": avg_ma,
        "energy_J_per_day": total / 1000.0 * A["supply_v"],
        "battery_days": A["battery_mah"] / avg_ma / 24.0,
        "awake_fraction": awake_s / 86400.0,
        "inference_share": inference_share,
    }


def main():
    out = {"assumptions": ASSUMPTIONS,
           "measured_s": {"per_reading": READING_S,
                          "per_window": WINDOW_S,
                          "create_interpreter": INTERPRETER_S,
                          "serial_line": SERIAL_S},
           "designs": {}}
    for sample_s in (30, 60, 120, 240):
        for design in ("always_awake", "light_sleep", "deep_sleep"):
            for cpu in ("low", "high"):
                boots = ("short", "long") if design == "deep_sleep" \
                    else ("short",)
                for boot in boots:
                    key = f"{sample_s}s|{design}|cpu_{cpu}"
                    if design == "deep_sleep":
                        key += f"|boot_{boot}"
                    r = day(sample_s, design, cpu, boot)
                    out["designs"][key] = r
                    print(f"{key:36s} {r['average_current_mA']:8.3f} mA"
                          f" {r['battery_days']:8.1f} days  inference "
                          f"{100 * r['inference_share']:.4f}%")
    # Logging one serial line per window, light sleep, 30 s.
    for log in (False, True):
        r = day(30, "light_sleep", "high", log_serial=log)
        out["designs"][f"30s|light_sleep|cpu_high|serial_{log}"] = r
    # Sampling period at which a powered-down DHT22 would pay off is
    # not modelled: the datasheet asks for 2 s after power-up.
    # Largest boot time for which deep sleep still beats light sleep.
    for cpu in ("low", "high"):
        for sample_s in (30, 240):
            saved = (A["light_sleep_ma"] - A["deep_sleep_ma"]) * sample_s
            extra = (INTERPRETER_S / A["readings_per_window"]) * \
                A["cpu_active_ma"][cpu]
            out[f"breakeven_boot_ms|{sample_s}s|cpu_{cpu}"] = \
                1000 * (saved - extra) / A["cpu_active_ma"][cpu]
    save_json("energy.json", out)
    for k, v in out.items():
        if k.startswith("breakeven"):
            print(k, round(v))


if __name__ == "__main__":
    main()
