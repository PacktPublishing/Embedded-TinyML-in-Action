"""Draws the Chapter 12 figures in black and white."""

import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402
from matplotlib.patches import FancyBboxPatch  # noqa: E402
from PIL import Image  # noqa: E402

HERE = Path(__file__).parent
RESULTS = HERE / "results"
OUT = HERE / "figures"
OUT.mkdir(exist_ok=True)
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 9,
                     "axes.edgecolor": "black", "axes.linewidth": 0.8})
WIDTH = 6.4
GREY = "#d9d9d9"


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


def box(ax, x, y, w, h, text, fill="white", size=7.5, bold=False):
    ax.add_patch(FancyBboxPatch((x, y), w, h,
                                boxstyle="round,pad=0.02,rounding_size=0.08",
                                fc=fill, ec="black", lw=1.0))
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center",
            fontsize=size, fontweight="bold" if bold else "normal")


def arrow(ax, x0, y0, x1, y1, style="-|>", ls="-"):
    ax.annotate("", xy=(x1, y1), xytext=(x0, y0),
                arrowprops=dict(arrowstyle=style, color="black", lw=1.0,
                                ls=ls))


def architecture():
    fig, ax = plt.subplots(figsize=(WIDTH, 3.6))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 5.6)
    ax.axis("off")
    ax.text(3.0, 5.35, "Greenhouse monitor", ha="center",
            fontweight="bold")
    ax.text(8.4, 5.35, "Network and server", ha="center",
            fontweight="bold")
    ax.plot([6.55, 6.55], [0.1, 5.2], color="black", lw=0.8, ls="--")
    # Device, top row: the data path.
    box(ax, 0.1, 3.95, 1.85, 1.0, "Sensor, cleaner,\nfeatures\n(Chapter 4)")
    box(ax, 2.15, 3.95, 2.1, 1.0, "Model in charge\n+ range threshold\n(Chapter 5)")
    box(ax, 4.45, 3.95, 1.95, 1.0, "Event reporter,\nhealth frames\n(Chapter 11)")
    # Device, middle row: what keeps it resilient.
    box(ax, 0.1, 2.3, 1.85, 1.15, "Supervisor:\nNORMAL,\nDEGRADED, SAFE",
        fill=GREY)
    box(ax, 2.15, 2.3, 2.1, 1.15, "Candidate model\nin shadow;\nweekly calibrator",
        fill=GREY)
    box(ax, 4.45, 2.3, 1.95, 1.15, "Uplink queue,\npolls, LoRaWAN\nclass A")
    # Device, bottom row: what survives a reset.
    box(ax, 0.1, 0.35, 6.3, 1.4,
        "Storage that survives a reset\n"
        "factory model in firmware  |  model slots A and B in flash\n"
        "update state, settings and calibration histograms in NVS",
        size=7.5)
    arrow(ax, 1.95, 4.45, 2.15, 4.45)
    arrow(ax, 4.25, 4.45, 4.45, 4.45)
    arrow(ax, 5.42, 3.95, 5.42, 3.45)
    arrow(ax, 3.2, 3.45, 3.2, 3.95)
    arrow(ax, 1.02, 3.45, 1.02, 3.95, style="<|-|>")
    arrow(ax, 3.2, 1.75, 3.2, 2.3, style="<|-|>")
    # Server side.
    box(ax, 6.8, 2.3, 1.3, 1.15, "Gateway\n(1% duty\ncycle)")
    box(ax, 8.35, 3.95, 1.6, 1.0, "Decoder,\nalarms, fleet\nhealth")
    box(ax, 8.35, 2.3, 1.6, 1.15, "Reference unit:\nall features")
    box(ax, 8.35, 0.35, 1.6, 1.4, "Retrain and\npackage with\na manifest",
        fill=GREY)
    ax.annotate("", xy=(6.8, 3.1), xytext=(6.4, 3.1),
                arrowprops=dict(arrowstyle="-|>", color="black", lw=1.0))
    ax.text(6.6, 3.55, "up", fontsize=7, ha="center", style="italic",
            bbox=dict(fc="white", ec="none", pad=0.5))
    ax.annotate("", xy=(6.4, 2.6), xytext=(6.8, 2.6),
                arrowprops=dict(arrowstyle="-|>", color="black", lw=1.0))
    ax.text(6.6, 2.05, "down", fontsize=7, ha="center", style="italic",
            bbox=dict(fc="white", ec="none", pad=0.5))
    arrow(ax, 7.45, 3.45, 8.35, 4.3)
    arrow(ax, 9.15, 2.3, 9.15, 1.75)
    arrow(ax, 8.35, 1.05, 7.45, 2.3)
    ax.text(7.2, 1.1, "settings,\nmodel\nfragments", fontsize=7,
            ha="right", style="italic")
    save(fig, "resilient_architecture.png")


STRATEGIES = {
    "frozen": ("Frozen factory model", "black", "-", 1.6),
    "recalibrate": ("Weekly recalibration on the device", "black",
                    "--", 1.2),
    "update": ("Model update every four weeks", "#7f7f7f", "-", 1.6),
    "update_recal": ("Updates and weekly recalibration", "black", ":",
                     1.6),
}
MONTHS = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep",
          "Oct", "Nov", "Dec"]


def year():
    d = json.loads((RESULTS / "drift_year.json").read_text())
    deploy = d["deploy_week"]
    fig, (top, bottom) = plt.subplots(
        2, 1, figsize=(WIDTH, 4.4), sharex=True,
        gridspec_kw={"height_ratios": [1, 2]})
    weeks = np.arange(52)
    cal = (weeks + deploy) % 52
    t = [d["device_t_mean_by_week"][str(int(c))] for c in cal]
    top.plot(weeks, t, color="black", lw=1.2)
    top.axhline(16.0, color="#7f7f7f", lw=0.8, ls="--")
    top.axhline(26.03, color="#7f7f7f", lw=0.8, ls="--")
    top.text(51.5, 26.4, "factory range", fontsize=7, ha="right",
             color="#4d4d4d")
    top.set_ylabel("Mean air\ntemperature (C)")
    clean(top)
    for s, (label, color, ls, lw) in STRATEGIES.items():
        fa = np.array([w["false_alarms_per_day"] for w in d["weekly"][s]])
        # Four-week centred average, so the lines can be told apart.
        kernel = np.ones(4) / 4
        smooth = np.convolve(np.r_[fa[:2], fa, fa[-1:]], kernel,
                             mode="valid")[:52]
        bottom.plot(weeks, smooth, color=color, ls=ls, lw=lw,
                    label=label)
    bottom.set_ylabel("False alarms per day\n(four-week average)")
    bottom.set_ylim(0, None)
    ticks = [w for w in weeks if (w + deploy) % 52 in
             [int(round(m * 52 / 12)) for m in range(12)]]
    bottom.set_xticks(ticks, [MONTHS[int(round(((w + deploy) % 52)
                                               * 12 / 52)) % 12]
                              for w in ticks])
    bottom.set_xlabel("Week after deployment (late April onwards)")
    bottom.legend(fontsize=7.5, frameon=False, loc="upper left")
    clean(bottom)
    save(fig, "drift_year.png")


def lifecycle():
    fig, ax = plt.subplots(figsize=(WIDTH, 3.3))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 4.6)
    ax.axis("off")
    checks = ["All\nfragments", "Package\nCRC", "Manifest",
              "Safety\nenvelope", "Model\nCRC", "Loads in\nTFLM",
              "Parity\nscore"]
    w, gap = 1.12, 0.26
    for k, name in enumerate(checks):
        x = 0.1 + k * (w + gap)
        box(ax, x, 3.2, w, 0.9, name)
        if k:
            arrow(ax, x - gap, 3.65, x, 3.65)
    ax.text(5.0, 4.4, "Checks on a received package, in order",
            ha="center", fontweight="bold", fontsize=8.5)
    box(ax, 6.5, 1.6, 3.4, 1.0,
        "Shadow for 24 h: decides nothing,\nits alarms are counted", fill=GREY)
    box(ax, 0.1, 1.6, 4.6, 1.0,
        "Refused: the current model stays in charge;\n"
        "the health frame reports which check failed")
    arrow(ax, 9.43, 3.2, 9.0, 2.6)
    for k in range(1, 7):
        x = 0.1 + k * (w + gap) + w / 2
        ax.plot([x, x], [3.2, 2.95], color="black", lw=0.8)
    ax.plot([0.1 + w + gap + w / 2, 0.1 + 6 * (w + gap) + w / 2],
            [2.95, 2.95], color="black", lw=0.8)
    arrow(ax, 2.4, 2.95, 2.4, 2.6)
    ax.text(3.9, 2.73, "any check fails", fontsize=7, style="italic")
    box(ax, 6.5, 0.15, 1.6, 0.95, "Promoted:\nnow in charge")
    box(ax, 8.3, 0.15, 1.6, 0.95, "Rejected:\nmore alarms")
    arrow(ax, 7.6, 1.6, 7.3, 1.1)
    arrow(ax, 8.8, 1.6, 9.1, 1.1)
    box(ax, 0.1, 0.15, 6.1, 0.95,
        "At every boot: the model in charge is checked again (model CRC,\n"
        "load, parity); if it fails, the factory model takes over. A candidate\n"
        "still in shadow at two boots in a row is dropped.", size=7)
    save(fig, "update_lifecycle.png")


def ladder():
    fig, ax = plt.subplots(figsize=(WIDTH, 2.4))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 3.2)
    ax.axis("off")
    rows = [
        ("NORMAL", "Model and range threshold;\nweekly recalibration",
         "All four fault types", "white"),
        ("DEGRADED", "Range threshold only;\nmodel cannot run",
         "Faults that move the means\n(vent, heater); not a stuck sensor",
         GREY),
        ("SAFE", "No detection; sensor has\nfailed for 10 minutes",
         "None: the health frame says so,\nso silence is not mistaken\nfor calm",
         "#a6a6a6"),
    ]
    ax.text(1.0, 3.0, "State", ha="center", fontweight="bold", fontsize=8)
    ax.text(4.2, 3.0, "What runs", ha="center", fontweight="bold",
            fontsize=8)
    ax.text(7.9, 3.0, "What it can still detect", ha="center",
            fontweight="bold", fontsize=8)
    for k, (state, runs, detects, fill) in enumerate(rows):
        y = 2.0 - k * 0.95
        box(ax, 0.1, y, 1.8, 0.8, state, fill=fill, bold=True, size=8)
        box(ax, 2.4, y, 3.6, 0.8, runs)
        box(ax, 6.3, y, 3.6, 0.8, detects)
    save(fig, "degradation_ladder.png")


if __name__ == "__main__":
    architecture()
    year()
    lifecycle()
    ladder()
