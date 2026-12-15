"""Draws the Chapter 9 figures in black and white.

The workflow and start-up diagrams are drawn from the firmware's
structure; the memory and monitor figures are drawn from
results/device_measurements.json and results/esp32_wokwi_log.txt.
"""

import json
import re
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import FancyBboxPatch  # noqa: E402

HERE = Path(__file__).parent
RESULTS = HERE / "results"
OUT = HERE / "figures"
OUT.mkdir(exist_ok=True)
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 9,
                     "axes.edgecolor": "black", "axes.linewidth": 0.8})
WIDTH = 6.4


def box(ax, x, y, w, h, text, fill="white", bold=False, size=8.5):
    ax.add_patch(FancyBboxPatch((x, y), w, h,
                                boxstyle="round,pad=0.02,rounding_size=0.08",
                                fc=fill, ec="black", lw=1.0))
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center",
            fontsize=size, fontweight="bold" if bold else "normal",
            wrap=True)


def arrow(ax, x0, y0, x1, y1):
    ax.annotate("", xy=(x1, y1), xytext=(x0, y0),
                arrowprops=dict(arrowstyle="-|>", color="black", lw=1.0))


def workflow():
    fig, ax = plt.subplots(figsize=(WIDTH, 3.6))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 6)
    ax.axis("off")
    ax.text(2.4, 5.7, "On the desktop", ha="center", fontweight="bold")
    ax.text(7.6, 5.7, "On the microcontroller", ha="center",
            fontweight="bold")
    ax.plot([5, 5], [0.2, 5.8], color="black", lw=0.8, ls="--")
    box(ax, 0.3, 4.5, 4.2, 0.8, "Trained Keras model\nand feature scaler")
    box(ax, 0.3, 3.2, 4.2, 0.8, "Convert to INT8 .tflite\n(one scale per layer)")
    box(ax, 0.3, 1.9, 4.2, 0.8, "Check operators and\ndesktop TFLM parity")
    box(ax, 0.3, 0.3, 1.3, 1.0, "Model\nbytes", fill="#d9d9d9", size=8)
    box(ax, 1.75, 0.3, 1.3, 1.0, "Manifest", fill="#d9d9d9", size=8)
    box(ax, 3.2, 0.3, 1.3, 1.0, "Parity\nwindows", fill="#d9d9d9", size=8)
    for x0, y0, x1, y1 in ((2.4, 4.5, 2.4, 4.0), (2.4, 3.2, 2.4, 2.7),
                           (2.4, 1.9, 0.95, 1.3), (2.4, 1.9, 2.4, 1.3),
                           (2.4, 1.9, 3.85, 1.3)):
        arrow(ax, x0, y0, x1, y1)
    box(ax, 5.5, 0.3, 4.2, 1.0, "Firmware build\n(resolver, arena, runner)")
    box(ax, 5.5, 1.9, 4.2, 0.8, "begin(): checksum, schema,\noperators, arena, interface")
    box(ax, 5.5, 3.2, 4.2, 0.8, "Parity check against\nPython's outputs")
    box(ax, 5.5, 4.5, 4.2, 0.8, "Monitoring: one inference\nper five-minute window",
        fill="#d9d9d9")
    arrow(ax, 4.5, 0.8, 5.5, 0.8)
    for y0, y1 in ((1.3, 1.9), (2.7, 3.2), (4.0, 4.5)):
        arrow(ax, 7.6, y0, 7.6, y1)
    fig.tight_layout()
    fig.savefig(OUT / "deployment_workflow.png", dpi=300)
    plt.close(fig)


def startup_checks():
    steps = [("1. CRC-32 of the model bytes", "Stale or corrupted model header"),
             ("2. Schema version", "Model built for another runtime"),
             ("3. Every operator registered", "Missing kernel, such as SOFTMAX"),
             ("4. AllocateTensors() in the arena", "Arena far too small"),
             ("5. Shapes, types, scales, zero points",
              "Hand-typed or out-of-date constants"),
             ("6. Parity windows", "Wrong weights, features, scaler,\n"
              "or threshold")]
    fig, ax = plt.subplots(figsize=(WIDTH, 4.0))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, len(steps) * 1.0 + 0.6)
    ax.axis("off")
    ax.text(2.4, len(steps) + 0.35, "Check, in order", ha="center",
            fontweight="bold")
    ax.text(7.7, len(steps) + 0.35, "Stops the deployment when",
            ha="center", fontweight="bold")
    for i, (check, fault) in enumerate(steps):
        y = len(steps) - 1 - i + 0.15
        fill = "#d9d9d9" if i == 5 else "white"
        box(ax, 0.2, y, 4.4, 0.7, check, fill=fill)
        box(ax, 5.6, y, 4.2, 0.7, fault, size=8)
        arrow(ax, 4.6, y + 0.35, 5.6, y + 0.35)
        if i < len(steps) - 1:
            arrow(ax, 2.4, y, 2.4, y - 0.3)
    ax.text(0.2, -0.05, "Steps 1 to 5 run inside ModelRunner::begin(); "
            "step 6 runs before the monitor starts.", fontsize=7.5)
    fig.tight_layout()
    fig.savefig(OUT / "startup_checks.png", dpi=300)
    plt.close(fig)


def memory():
    dev = json.loads((RESULTS / "device_measurements.json").read_text())
    b = dev["build_sizes_bytes"]
    names = [("esp32dev_single", "One model"),
             ("esp32dev_two_models", "Two models"),
             ("esp32dev_allops", "One model,\nevery kernel"),
             ("esp32dev", "Two models,\ndiagnostics")]
    fig, (a, c) = plt.subplots(1, 2, figsize=(WIDTH, 2.8), sharey=True)
    y = list(range(len(names)))[::-1]
    for ax, key, title in ((a, "flash", "Flash (KB)"), (c, "ram", "Static RAM (KB)")):
        vals = [b[k][key] / 1024 for k, _ in names]
        ax.barh(y, vals, color="#bfbfbf", edgecolor="black", lw=0.8,
                height=0.6)
        for yy, v in zip(y, vals):
            ax.text(v + max(vals) * 0.02, yy, f"{v:.1f}", va="center",
                    fontsize=8)
        ax.set_title(title, fontsize=9)
        ax.set_xlim(0, max(vals) * 1.25)
        ax.spines[["top", "right"]].set_visible(False)
        ax.tick_params(axis="x", labelsize=8)
    a.set_yticks(y, [n for _, n in names], fontsize=8)
    fig.tight_layout()
    fig.savefig(OUT / "build_memory.png", dpi=300)
    plt.close(fig)


def monitor():
    pat = re.compile(r"Window (\d+) \((\d+):(\d+)\): ([\d.]+) C .*model "
                     r"([\d.]+) (ok|flag)")
    rows = [pat.search(l) for l in
            (RESULTS / "esp32_wokwi_log.txt").read_text().splitlines()]
    rows = [r for r in rows if r]
    win = [int(r.group(1)) for r in rows]
    temp = [float(r.group(4)) for r in rows]
    score = [float(r.group(5)) for r in rows]
    fig, (t, s) = plt.subplots(2, 1, figsize=(WIDTH, 4.0), sharex=True)
    for ax in (t, s):
        ax.axvspan(16.5, 28.5, fc="none", hatch="///", ec="#808080", lw=0)
        ax.axvspan(29.5, 50.5, fc="#ececec", ec="none")
        ax.spines[["top", "right"]].set_visible(False)
    t.plot(win, temp, color="black", marker="o", ms=3, lw=1.2)
    t.axhline(26.03, color="black", ls="--", lw=0.9)
    t.text(1, 26.1, "Range limit 26.03 °C", fontsize=7.5, va="bottom")
    t.set_ylabel("Window mean (°C)")
    t.axvline(38, color="black", lw=0.6, ls=":")
    t.text(38.4, 21.0, "ALARM: range\nthreshold", fontsize=7.5,
           bbox=dict(fc="white", ec="none", pad=1))
    s.plot(win, score, color="black", marker="s", ms=3, lw=1.2)
    s.axhline(0.0579, color="black", ls="--", lw=0.9)
    s.text(31, 0.062, "Threshold 0.0579", fontsize=7.5, va="bottom")
    s.set_ylabel("Autoencoder score")
    s.axvline(18, color="black", lw=0.6, ls=":")
    s.text(18.4, 0.072, "ALARM:\nautoencoder", fontsize=7.5,
           bbox=dict(fc="white", ec="none", pad=1))
    s.set_xlabel("Window (five simulated minutes each)")
    s.set_xlim(0.5, 50.5)
    t.text(22.5, 27.05, "Sensor stuck", ha="center", fontsize=7.5,
           bbox=dict(fc="white", ec="none", pad=1))
    t.text(44.5, 27.05, "Vent stuck", ha="center", fontsize=7.5,
           bbox=dict(fc="white", ec="none", pad=1))
    t.set_ylim(20, 27.6)
    fig.tight_layout()
    fig.savefig(OUT / "monitor_run.png", dpi=300)
    plt.close(fig)


if __name__ == "__main__":
    workflow()
    startup_checks()
    memory()
    monitor()
    print("Figures written to", OUT)
