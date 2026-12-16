"""Draws the Chapter 10 figures in black and white from the result
files."""

import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from PIL import Image  # noqa: E402

HERE = Path(__file__).parent
RESULTS = HERE / "results"
OUT = HERE / "figures"
OUT.mkdir(exist_ok=True)
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 9,
                     "axes.edgecolor": "black", "axes.linewidth": 0.8})
WIDTH = 6.4
CONDITIONS = ["vent_stuck", "heater_failed", "irrigation_missed",
              "sensor_stuck"]
LABELS = {"vent_stuck": "Vent stuck", "heater_failed": "Heater failed",
          "irrigation_missed": "Irrigation missed",
          "sensor_stuck": "Sensor stuck"}


def load(name):
    return json.loads((RESULTS / name).read_text())


def save(fig, name):
    fig.tight_layout()
    path = OUT / name
    fig.savefig(path, dpi=300)
    plt.close(fig)
    im = Image.open(path)
    bg = Image.new("RGB", im.size, "white")
    bg.paste(im, mask=im.split()[3] if im.mode == "RGBA" else None)
    bg.convert("L").save(path)


def clean(ax):
    ax.spines[["top", "right"]].set_visible(False)


def accuracy_figure():
    m = load("window_metrics.json")["detectors"]
    names = list(m)
    acc = [100 * m[n]["window"]["accuracy"] for n in names]
    found = [sum(m[n]["episode"][c]["detected"] for c in CONDITIONS)
             for n in names]
    total = sum(m[names[0]]["episode"][c]["episodes"]
                for c in CONDITIONS)
    fig, (a, b) = plt.subplots(1, 2, figsize=(WIDTH, 3.0),
                               sharey=True)
    y = list(range(len(names)))[::-1]
    a.barh(y, acc, color="#bfbfbf", edgecolor="black", height=0.6)
    a.set_xlim(85, 100)
    a.set_title("Window accuracy (%)", fontsize=9)
    for yy, v in zip(y, acc):
        a.text(v + 0.2, yy, f"{v:.1f}", va="center", fontsize=8)
    b.barh(y, found, color="white", edgecolor="black", hatch="///",
           height=0.6)
    b.set_xlim(0, total * 1.18)
    b.set_title(f"Fault episodes detected (of {total})", fontsize=9)
    for yy, v in zip(y, found):
        b.text(v + 2, yy, str(v), va="center", fontsize=8)
    a.set_yticks(y, names, fontsize=8)
    for ax in (a, b):
        clean(ax)
        ax.tick_params(axis="x", labelsize=8)
    save(fig, "accuracy_versus_detection.png")


def latency_figure():
    d = load("device_measurements.json")
    stages = [
        ("Range threshold", d["per_window_us"]["range_batch"]),
        ("Decision tree", d["per_window_us"]["tree_batch"]),
        ("Rolling z-score", d["per_window_us"]["zscore_batch"]),
        ("Standardise features", d["per_window_us"]["standardise_batch"]),
        ("Compute features", d["per_window_us"]["features_median"]),
        ("Autoencoder Invoke()", d["invoke_us"]["greenhouse_int8"]),
        ("Create interpreter", d["create_interpreter_us"]),
        ("DHT22 read", d["per_reading_us"]["dht22_read"]),
        ("Serial line (78 chars)", d["serial"]["flush_us"]),
        ("CRC-32 of the model", d["crc32_model_us"]),
    ]
    fig, ax = plt.subplots(figsize=(WIDTH, 3.4))
    y = list(range(len(stages)))
    vals = [v for _, v in stages]
    fills = ["#404040" if "Autoencoder" in n else "#bfbfbf"
             for n, _ in stages]
    ax.barh(y, vals, color=fills, edgecolor="black", height=0.6)
    ax.set_xscale("log")
    ax.set_xlim(1, 100000)
    ax.set_yticks(y, [n for n, _ in stages], fontsize=8)
    for yy, v in zip(y, vals):
        text = f"{v:,.0f} µs" if v >= 10 else f"{v:.1f} µs"
        ax.text(v * 1.15, yy, text, va="center", fontsize=8)
    ax.set_xlabel("Time on the ESP32 at 240 MHz (µs, log scale)")
    clean(ax)
    save(fig, "stage_latency.png")


def energy_figure():
    e = load("energy.json")["designs"]
    keys = [("30s|light_sleep|cpu_high", "Light sleep"),
            ("30s|deep_sleep|cpu_high|boot_long",
             "Deep sleep,\n300 ms boot"),
            ("30s|deep_sleep|cpu_high|boot_short",
             "Deep sleep,\n100 ms boot"),
            ("240s|deep_sleep|cpu_high|boot_short",
             "Deep sleep, 100 ms\nboot, 240 s sampling")]
    parts = [("sleep", "ESP32 asleep", "white", ""),
             ("wake_up", "Waking and booting", "#bfbfbf", ""),
             ("dht22", "DHT22 (standby and reading)", "white", "///"),
             ("sensor_and_pipeline", "Reading and pipeline", "#808080", ""),
             ("window_and_decision", "Features, detectors, interpreter",
              "#202020", "")]
    fig, ax = plt.subplots(figsize=(WIDTH, 3.0))
    y = list(range(len(keys)))[::-1]
    for yy, (k, _) in zip(y, keys):
        left = 0.0
        for p, label, fill, hatch in parts:
            v = e[k]["charge_mAs_per_day"].get(p, 0.0) / 86400.0
            ax.barh(yy, v, left=left, color=fill, hatch=hatch,
                    edgecolor="black", height=0.6,
                    label=label if yy == y[0] else None)
            left += v
        ax.text(left + 0.01, yy, f"{e[k]['average_current_mA']:.3f} mA,"
                f" {e[k]['battery_days']:.0f} days", va="center",
                fontsize=8)
    ax.set_yticks(y, [n for _, n in keys], fontsize=8)
    ax.set_xlim(0, 1.25)
    ax.set_xlabel("Average current (mA), 2,000 mAh battery")
    ax.legend(fontsize=7, loc="lower right", frameon=False)
    clean(ax)
    save(fig, "energy_breakdown.png")


def sampling_figure():
    runs = [load(f"sampling_stride{s}.json") for s in (1, 2, 4, 8)]
    e = load("energy.json")["designs"]
    secs = [r["sample_seconds"] for r in runs]
    fig, (a, b) = plt.subplots(1, 2, figsize=(WIDTH, 2.9))
    marks = {"vent_stuck": "o", "heater_failed": "s",
             "irrigation_missed": "^", "sensor_stuck": "D"}
    for c in ("vent_stuck", "heater_failed", "sensor_stuck"):
        delays = [r["combined"][c]["median_delay_min"] for r in runs]
        a.plot(secs, delays, color="black", marker=marks[c], ms=4,
               lw=1.0, label=LABELS[c])
    a.set_xscale("log", base=2)
    a.set_xticks(secs, [str(s) for s in secs])
    a.set_xlabel("Sampling period (s)")
    a.set_ylabel("Median delay to alarm (min)")
    a.legend(fontsize=7, frameon=False)
    for design, style, label in (
            ("deep_sleep|cpu_high|boot_short", "-", "Deep sleep"),
            ("light_sleep|cpu_high", "--", "Light sleep")):
        days = [e[f"{s}s|{design}"]["battery_days"] for s in secs]
        b.plot(secs, days, color="black", ls=style, marker="o", ms=4,
               lw=1.0, label=label)
    b.set_xscale("log", base=2)
    b.set_xticks(secs, [str(s) for s in secs])
    b.set_xlabel("Sampling period (s)")
    b.set_ylabel("Battery life (days)")
    b.legend(fontsize=7, frameon=False)
    for ax in (a, b):
        clean(ax)
        ax.tick_params(labelsize=8)
    save(fig, "sampling_tradeoff.png")


if __name__ == "__main__":
    accuracy_figure()
    latency_figure()
    energy_figure()
    if all((RESULTS / f"sampling_stride{s}.json").exists()
           for s in (1, 2, 4, 8)):
        sampling_figure()
    print("Figures written to", OUT)
