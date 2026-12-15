"""Draws the Chapter 5 data figure from the deployed models."""

import json

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.ticker import FuncFormatter, MultipleLocator

from common import (FIGURES, RESULTS, ROOT, load, scaled,
                    tflite_scores)

INK, MUTED, GRID, LIGHT = "#000000", "#555555", "#dddddd", "#e6e6e6"
plt.rcParams.update({
    "font.family": "DejaVu Sans", "font.size": 9,
    "axes.edgecolor": MUTED, "axes.labelcolor": INK,
    "xtick.color": MUTED, "ytick.color": MUTED,
    "axes.spines.top": False, "axes.spines.right": False,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.6,
    "legend.frameon": False, "savefig.dpi": 300,
    "savefig.bbox": "tight",
})
CLOCK = FuncFormatter(lambda h, _: f"{int(h) % 24:02d}:00")


def episode(test, condition, pick):
    """Second day of a test episode with a visible effect."""
    ids = sorted(test[(test.condition == condition) &
                      (test.label == 1)].episode.unique())
    ep = test[test.episode == ids[pick]]
    return ep[ep["sample"] >= 2880]


def main():
    data, mean, scale = load()
    ae = json.loads((RESULTS / "autoencoder.json").read_text())
    blob = (ROOT / "greenhouse_autoencoder_int8.tflite").read_bytes()
    test = data[data.split == "test"]
    limits = ae["range_limits"]["t_mean"]
    threshold = ae["int8"]["threshold"]

    cases = (("Ventilation stuck closed", episode(test, "vent_stuck", 0)),
             ("Sensor stuck", episode(test, "sensor_stuck", 2)))
    fig, axes = plt.subplots(2, 2, figsize=(6.6, 4.6), sharex="col")
    for col, (title, ep) in enumerate(cases):
        hours = (ep["sample"].to_numpy() - 2880) / 120.0
        active = ep.active.to_numpy() == 1
        scores = tflite_scores(blob, scaled(ep, mean, scale))
        for ax in axes[:, col]:
            ax.fill_between(hours, 0, 1, where=active, color=LIGHT,
                            transform=ax.get_xaxis_transform(),
                            step="mid", lw=0)
        top, bottom = axes[0, col], axes[1, col]
        top.plot(hours, ep.t_mean, color=INK, lw=1.2)
        for lim in limits:
            top.axhline(lim, color=MUTED, lw=1.0, ls=(0, (4, 2)))
        top.set_title(title, fontsize=9, loc="left")
        bottom.plot(hours, scores, color=INK, lw=1.0)
        bottom.axhline(threshold, color=MUTED, lw=1.0, ls=(0, (4, 2)))
        bottom.set_yscale("log")
        bottom.xaxis.set_major_locator(MultipleLocator(6))
        bottom.xaxis.set_major_formatter(CLOCK)
        bottom.set_xlabel("Time of day")
        bottom.set_xlim(0, 24)
    axes[0, 0].set_ylabel("Window mean (°C)")
    axes[1, 0].set_ylabel("Autoencoder score")
    axes[0, 1].text(23.5, limits[1] + 0.3, "Range limits", ha="right",
                    va="bottom", fontsize=8, color=MUTED)
    axes[1, 1].text(0.5, threshold * 0.8, "Threshold", ha="left",
                    va="top", fontsize=8, color=MUTED)
    fig.text(0.5, -0.02, "Shaded: fault active", ha="center",
             fontsize=8, color=MUTED)
    fig.tight_layout()
    fig.savefig(FIGURES / "detector_timelines.png")
    print("figure written")


if __name__ == "__main__":
    main()
