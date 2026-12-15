"""Draws the Chapter 4 data figures from the experiment results."""

import json
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.ticker import FuncFormatter, MultipleLocator

CLOCK = FuncFormatter(
    lambda h, _: f"{int(h):02d}:{int(round((h % 1) * 60)):02d}")

ROOT = Path(__file__).parent
RESULTS = ROOT / "results"
FIGURES = ROOT / "figures"
FIGURES.mkdir(exist_ok=True)

# Black and white only, as in the other chapters' figures.
INK, MUTED, GRID, LIGHT = "#000000", "#555555", "#dddddd", "#bdbdbd"
plt.rcParams.update({
    "font.family": "DejaVu Sans", "font.size": 10,
    "axes.edgecolor": MUTED, "axes.labelcolor": INK,
    "xtick.color": MUTED, "ytick.color": MUTED,
    "axes.spines.top": False, "axes.spines.right": False,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.6,
    "legend.frameon": False, "savefig.dpi": 300,
    "savefig.bbox": "tight",
})


def moving_average(x, n):
    out = np.empty_like(x)
    for i in range(len(x)):
        out[i] = x[max(0, i - n + 1):i + 1].mean()
    return out


def median(x, n):
    out = np.empty_like(x)
    for i in range(len(x)):
        out[i] = np.median(x[max(0, i - n + 1):i + 1])
    return out


def filled(x):
    x = x.copy()
    for i in range(1, len(x)):
        if np.isnan(x[i]):
            x[i] = x[i - 1]
    return x


# ------------------------------------------------ smoothing
trace = pd.read_csv(RESULTS / "trace.csv")
fig, (top, bottom) = plt.subplots(2, 1, figsize=(6.4, 5.6))

spikes = trace[trace.run == 1]
raw = filled(spikes.raw_t.to_numpy())
window = (spikes.hour >= 10) & (spikes.hour < 12)
hours = spikes.hour[window]
top.plot(hours, spikes.true_t[window], color=LIGHT, lw=3.0,
         label="True air temperature")
top.plot(hours, raw[window], color=MUTED, lw=0.6, marker=".",
         ms=3, label="Raw readings")
top.plot(hours, moving_average(raw, 5)[window], color=INK, lw=1.3,
         ls=(0, (4, 2)), label="Moving average (5)")
top.plot(hours, median(raw, 5)[window], color=INK, lw=1.3,
         label="Median (5)")
top.set_ylabel("Temperature (°C)")
top.xaxis.set_major_locator(MultipleLocator(0.25))
top.xaxis.set_major_formatter(CLOCK)
top.set_title("Frequent spikes", fontsize=10, loc="left")
top.legend(ncol=2, fontsize=8, loc="upper left")

normal = trace[trace.run == 0]
rh = filled(normal.raw_rh.to_numpy())
window = (normal.hour >= 13.75) & (normal.hour < 15.0)
hours = normal.hour[window]
bottom.plot(hours, normal.true_rh[window], color=LIGHT, lw=3.0,
            label="True humidity")
bottom.plot(hours, rh[window], color=MUTED, lw=0.6, marker=".",
            ms=3, label="Raw readings")
bottom.plot(hours, moving_average(rh, 15)[window], color=INK,
            lw=1.3, ls=(0, (4, 2)), label="Moving average (15)")
bottom.plot(hours, median(rh, 5)[window], color=INK, lw=1.3,
            label="Median (5)")
bottom.set_xlabel("Time of day")
bottom.xaxis.set_major_locator(MultipleLocator(0.25))
bottom.xaxis.set_major_formatter(CLOCK)
bottom.set_ylabel("Relative humidity (%)")
bottom.set_title("Irrigation at 14:00", fontsize=10, loc="left")
bottom.legend(ncol=2, fontsize=8, loc="lower right")
fig.tight_layout()
fig.savefig(FIGURES / "smoothing_effects.png")
plt.close(fig)

# ------------------------------------------------ running sums
results = json.loads((RESULTS / "pipeline_experiments.json").read_text())
rows = results["running_sums"]
summary = results["running_sums_summary"]
days = [r["day"] for r in rows]
fig, ax = plt.subplots(figsize=(6.0, 3.2))
ax.plot(days, [r["worst_so_far"] for r in rows], color=INK, lw=1.6,
        label="float32 running sums: largest error so far")
ax.axhline(summary["median_true_variance"], color=MUTED, lw=1.0,
           ls=(0, (4, 2)), label="Typical window variance")
ax.axhline(0, color=INK, lw=0.8)
ax.text(59, 0.0012, "int16 values with int32 sums: no error",
        ha="right", va="bottom", fontsize=8, color=INK)
ax.set_xlabel("Days of continuous operation")
ax.set_ylabel("Variance error (°C²)")
ax.set_xlim(0, 60)
ax.set_ylim(-0.001, 0.04)
ax.legend(loc="upper left", fontsize=8)
fig.savefig(FIGURES / "running_sum_drift.png")
plt.close(fig)
print("figures written")
