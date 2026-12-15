"""Draws the chapter's data figures from the saved experiment results."""

import json

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.ticker import FixedLocator, FuncFormatter, NullLocator

from common import FIGURES, RESULTS, ROOT, arrays, load_soak, load_splits, tflite_scores

PLAIN = FuncFormatter(lambda v, _: f"{v:,.0f}" if v >= 1 else f"{v:g}")

# Black and white only: series are told apart by line style, marker
# shape, and hatching, so the figures print clearly in greyscale.
INK, MUTED, GRID, LIGHT = "#000000", "#555555", "#dddddd", "#bdbdbd"

plt.rcParams.update({
    "font.family": "DejaVu Sans", "font.size": 10, "axes.edgecolor": MUTED,
    "axes.labelcolor": INK, "xtick.color": MUTED, "ytick.color": MUTED,
    "axes.spines.top": False, "axes.spines.right": False, "axes.grid": True,
    "grid.color": GRID, "grid.linewidth": 0.6, "legend.frameon": False,
    "savefig.dpi": 300, "savefig.bbox": "tight",
})

# ------------------------------------------------ learning curve
exp1 = json.loads((RESULTS / "training_experiment.json").read_text())
curve = exp1["learning_curve"]
epochs = np.arange(1, len(curve["loss"]) + 1)
fig, ax = plt.subplots(figsize=(6.0, 3.4))
# The curves nearly coincide, so training is a wide grey line and
# validation a thin black dashed line drawn over it.
ax.plot(epochs, curve["loss"], color="#9e9e9e", lw=3.2, ls="-",
        label="Training loss")
ax.plot(epochs, curve["val_loss"], color=INK, lw=1.2, ls=(0, (4, 2)),
        label="Validation loss")
best = curve["best_epoch"]
ax.axvline(best, color=MUTED, lw=1, ls=":")
ax.annotate(f"Best epoch {best}\n(weights restored)", xy=(best, curve["val_loss"][best - 1]),
            xytext=(best - 95, max(curve["val_loss"]) * 0.35), color=INK, fontsize=9,
            arrowprops={"arrowstyle": "-", "color": MUTED, "lw": 0.8})
ax.set_yscale("log")
ax.yaxis.set_major_locator(FixedLocator([0.02, 0.03, 0.05, 0.1, 0.2, 0.5]))
ax.yaxis.set_minor_locator(NullLocator())
ax.yaxis.set_major_formatter(PLAIN)
ax.set_xlabel("Epoch")
ax.set_ylabel("Reconstruction loss (MSE, log scale)")
ax.legend(loc="upper center")
fig.savefig(FIGURES / "learning_curve.png")
plt.close(fig)

# ------------------------------------------------ size versus detection
sweep = json.loads((RESULTS / "size_sweep.json").read_text())
selected = (sweep["selected"]["hidden"], sweep["selected"]["bottleneck"])
fig, ax = plt.subplots(figsize=(6.0, 3.6))
for label, style, marker, face, rows in (
        ("Hidden width sweep (bottleneck 6)", "-", "o", INK,
         [r for r in sweep["configs"] if r["bottleneck"] == 6]),
        ("Bottleneck sweep (hidden width 32)", (0, (5, 3)), "s", "white",
         [r for r in sweep["configs"] if r["hidden"] == 32])):
    rows = sorted(rows, key=lambda r: r["parameters"])
    x = [r["parameters"] for r in rows]
    y = [r["test_f1"] for r in rows]
    e = [r["test_f1_std"] for r in rows]
    ax.errorbar(x, y, yerr=e, color=INK, lw=1.6, ls=style, marker=marker,
                ms=6, mfc=face, mec=INK, mew=1.3, capsize=3, label=label)
    for r in rows:
        key = (r["hidden"], r["bottleneck"])
        # Offsets keep labels clear of neighbouring points and the selection ring.
        dx, dy, ha = {(32, 2): (-14, 4, "right"), (32, 4): (10, -2, "left"),
                      (32, 6): (10, -12, "left"), (32, 16): (10, -4, "left"),
                      (32, 8): (-8, 6, "right")}.get(key, (0, 8, "center"))
        ax.annotate(f"{r['hidden']}-{r['bottleneck']}", (r["parameters"], r["test_f1"]),
                    textcoords="offset points", xytext=(dx, dy), ha=ha,
                    fontsize=8, color=INK)
chosen = next(r for r in sweep["configs"] if (r["hidden"], r["bottleneck"]) == selected)
ax.scatter([chosen["parameters"]], [chosen["test_f1"]], s=260, facecolors="none",
           edgecolors=INK, linewidths=1.2, zorder=5)
ax.set_xscale("log")
ax.xaxis.set_major_locator(FixedLocator([200, 500, 1000, 2000, 3000]))
ax.xaxis.set_minor_locator(NullLocator())
ax.xaxis.set_major_formatter(PLAIN)
ax.set_xlabel("Trainable parameters (log scale)")
ax.set_ylabel("Test F1 score (mean of 3 seeds)")
ax.legend(loc="lower right", fontsize=8.5)
fig.savefig(FIGURES / "size_sweep.png")
plt.close(fig)

# ------------------------------------------------ INT8 score distribution
data, mean, scale = load_splits()
soak = load_soak(mean, scale)
test = data[data.split == "test"]
blob = (ROOT / "deployed_autoencoder_int8.tflite").read_bytes()
compression = json.loads((RESULTS / "compression.json").read_text())
threshold = compression["quantisation"]["int8"]["threshold"]
healthy = tflite_scores(blob, arrays(soak))
faulty = tflite_scores(blob, arrays(test[test.fault != "none"]))
bins = np.logspace(np.log10(min(healthy.min(), faulty.min())),
                   np.log10(max(healthy.max(), faulty.max())), 60)
fig, ax = plt.subplots(figsize=(6.0, 3.4))
ax.hist(healthy, bins=bins, color=LIGHT, edgecolor=LIGHT, density=True,
        label="Healthy (day-long soak runs)")
ax.hist(faulty, bins=bins, histtype="step", color=INK, lw=1.3, hatch="////",
        density=True, label="Faulty (test machines)")
ax.axvline(threshold, color=INK, lw=1.2, ls="--")
ax.text(threshold * 1.08, ax.get_ylim()[1] * 0.55, f"INT8 threshold\n{threshold:.3f}",
        color=INK, fontsize=9, va="top")
ax.set_xscale("log")
ax.xaxis.set_major_locator(FixedLocator([0.03, 0.1, 0.3, 1, 3, 10, 30]))
ax.xaxis.set_minor_locator(NullLocator())
ax.xaxis.set_major_formatter(PLAIN)
ax.set_xlabel("Anomaly score: INT8 reconstruction error (log scale)")
ax.set_ylabel("Density")
ax.legend(loc="upper right", fontsize=8.5, frameon=True, facecolor="white", edgecolor="white", framealpha=1)
fig.savefig(FIGURES / "int8_score_distribution.png")
plt.close(fig)
print("Figures written to", FIGURES)
