"""Figures and worked numbers for the appendix.

No new experiments: everything here comes from the Chapter 5 dataset,
model, and detectors. The script draws the autoencoder of Chapter 5,
plots its scores on normal and anomalous test windows against its
threshold, and counts the window-level confusion matrix of the
deployed monitor (INT8 autoencoder OR range threshold, two-window
confirmation) to show how the metrics in the appendix are computed.
"""

import importlib.util
import json
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

HERE = Path(__file__).parent
CH5 = HERE.parent / "Chapter05" / "model"
OUT = HERE / "figures"
RESULTS = HERE / "results"
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 9,
                     "axes.edgecolor": "black", "axes.linewidth": 0.8})
WIDTH = 6.4


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


sys.path.insert(0, str(CH5))
ch5 = _load("common", CH5 / "common.py")
classic = _load("classic_detectors", CH5 / "classic_detectors.py")


def save(fig, name):
    fig.tight_layout()
    path = OUT / name
    fig.savefig(path, dpi=300)
    plt.close(fig)
    im = Image.open(path)
    bg = Image.new("RGB", im.size, "white")
    bg.paste(im, mask=im.split()[3] if im.mode == "RGBA" else None)
    bg.convert("L").save(path)


def autoencoder_diagram():
    sizes = [13, 32, 6, 32, 13]
    labels = ["Input\n13 features", "Dense 32\nReLU", "Bottleneck\n6, ReLU",
              "Dense 32\nReLU", "Output\n13 features"]
    fig, ax = plt.subplots(figsize=(WIDTH, 3.0))
    ax.axis("off")
    xs = np.linspace(0.5, 9.5, len(sizes))
    shown = [min(s, 9) for s in sizes]
    pts = []
    for x, n, s in zip(xs, shown, sizes):
        ys = np.linspace(-n / 2, n / 2, n) * 0.32
        pts.append([(x, y) for y in ys])
    for a, b in zip(pts[:-1], pts[1:]):
        for p in a:
            for q in b:
                ax.plot([p[0], q[0]], [p[1], q[1]], color="#bfbfbf",
                        lw=0.3, zorder=1)
    for layer, n, s in zip(pts, shown, sizes):
        for k, (x, y) in enumerate(layer):
            ax.add_patch(plt.Circle((x, y), 0.12, fc="white",
                                    ec="black", lw=0.9, zorder=2))
        if s > n:
            ax.text(layer[0][0], 0, "⋮", ha="center", va="center",
                    fontsize=12, zorder=3,
                    bbox=dict(fc="white", ec="none", pad=0))
    for x, label in zip(xs, labels):
        ax.text(x, -2.0, label, ha="center", va="top", fontsize=8)
    ax.annotate("", xy=(4.6, 2.05), xytext=(0.5, 2.05),
                arrowprops=dict(arrowstyle="-|>", lw=0.9))
    ax.text(2.55, 2.2, "Encoder: compress", ha="center", fontsize=8)
    ax.annotate("", xy=(9.5, 2.05), xytext=(5.4, 2.05),
                arrowprops=dict(arrowstyle="-|>", lw=0.9))
    ax.text(7.45, 2.2, "Decoder: reconstruct", ha="center",
            fontsize=8)
    ax.set_xlim(-0.2, 10.2)
    ax.set_ylim(-2.9, 2.6)
    ax.set_aspect("equal")
    save(fig, "autoencoder.png")


def scores_and_metrics():
    data, mean, scale = ch5.load()
    info = json.loads((CH5 / "results" / "autoencoder.json").read_text())
    blob = (CH5 / "greenhouse_autoencoder_int8.tflite").read_bytes()
    threshold = info["int8"]["threshold"]
    test = data[data.split == "test"]
    s = ch5.tflite_scores(blob, ch5.scaled(test, mean, scale))
    normal = s[(test.condition == "normal").values]
    anomalous = s[(test.label == 1).values]

    fig, ax = plt.subplots(figsize=(WIDTH, 2.8))
    bins = np.logspace(-3, 1.5, 60)
    ax.hist(normal, bins=bins, weights=np.full(len(normal),
                                                100 / len(normal)),
            color="#bfbfbf", edgecolor="black", lw=0.4,
            label="Windows of normal episodes")
    ax.hist(anomalous, bins=bins, weights=np.full(len(anomalous),
                                                  100 / len(anomalous)),
            histtype="step", color="black", lw=1.4,
            label="Anomalous windows of fault episodes")
    ax.axvline(threshold, color="black", ls="--", lw=1.0)
    ax.text(threshold * 1.12, ax.get_ylim()[1] * 0.6,
            f"threshold {threshold:.4f}", fontsize=8)
    ax.set_xscale("log")
    ax.set_xlabel("Reconstruction error (log scale)")
    ax.set_ylabel("Share of windows (%)")
    ax.legend(frameon=False, fontsize=8, loc="upper right")
    ax.spines[["top", "right"]].set_visible(False)
    save(fig, "score_distribution.png")

    # Window-level confusion matrix of the deployed monitor.
    limits = info["range_limits"]
    raw = (s > threshold) | classic.range_alarm(test, limits)
    alarm = ch5.confirm(raw, test.episode.values)
    truth = test.label.values == 1
    tp = int((alarm & truth).sum())
    fp = int((alarm & ~truth).sum())
    fn = int((~alarm & truth).sum())
    tn = int((~alarm & ~truth).sum())
    out = {
        "threshold": threshold,
        "windows": int(len(test)),
        "tp": tp, "fp": fp, "fn": fn, "tn": tn,
        "precision": tp / (tp + fp),
        "recall": tp / (tp + fn),
        "f1": 2 * tp / (2 * tp + fp + fn),
        "false_positive_rate": fp / (fp + tn),
        "normal_above_threshold": float((normal > threshold).mean()),
        "anomalous_above_threshold": float(
            (anomalous > threshold).mean()),
    }
    (RESULTS / "appendix_metrics.json").write_text(
        json.dumps(out, indent=2))
    print(json.dumps(out, indent=2))


if __name__ == "__main__":
    OUT.mkdir(exist_ok=True)
    RESULTS.mkdir(exist_ok=True)
    autoencoder_diagram()
    scores_and_metrics()
