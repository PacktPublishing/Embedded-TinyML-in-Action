"""Draws the Chapter 11 figures in black and white."""

import json
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
from matplotlib.patches import FancyBboxPatch  # noqa: E402
from PIL import Image  # noqa: E402

from radio import MAX_PAYLOAD, time_on_air  # noqa: E402

HERE = Path(__file__).parent
RESULTS = HERE / "results"
OUT = HERE / "figures"
OUT.mkdir(exist_ok=True)
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 9,
                     "axes.edgecolor": "black", "axes.linewidth": 0.8})
WIDTH = 6.4
NAMES = {"stream": "Stream every\nwindow", "summary": "Summary every\n30 minutes",
         "event": "Alarm changes\nand heartbeat",
         "event_status": "Alarm changes,\nstatus, heartbeat"}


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


def box(ax, x, y, w, h, text, fill="white", size=8):
    ax.add_patch(FancyBboxPatch((x, y), w, h,
                                boxstyle="round,pad=0.02,rounding_size=0.08",
                                fc=fill, ec="black", lw=1.0))
    ax.text(x + w / 2, y + h / 2, text, ha="center", va="center",
            fontsize=size)


def arrow(ax, x0, y0, x1, y1):
    ax.annotate("", xy=(x1, y1), xytext=(x0, y0),
                arrowprops=dict(arrowstyle="-|>", color="black", lw=1.0))


def architecture():
    fig, ax = plt.subplots(figsize=(WIDTH, 3.0))
    ax.set_xlim(0, 10)
    ax.set_ylim(0, 4.6)
    ax.axis("off")
    ax.text(3.6, 4.35, "On the device", ha="center",
            fontweight="bold")
    ax.text(8.7, 4.35, "Receiving side", ha="center",
            fontweight="bold")
    ax.plot([7.45, 7.45], [0.1, 4.2], color="black", lw=0.8, ls="--")
    box(ax, 0.1, 2.9, 2.1, 0.95, "Sensor and\nfeature pipeline")
    box(ax, 2.6, 2.9, 2.1, 0.95, "Detectors and\nconfirmation")
    box(ax, 5.1, 2.9, 2.1, 0.95, "Event reporter:\nwhat to send, when",
        fill="#d9d9d9")
    box(ax, 0.1, 0.6, 2.1, 0.95, "Binary codec:\n8-byte frames")
    box(ax, 2.6, 0.6, 2.1, 0.95, "Uplink queue:\nduty cycle, retries")
    box(ax, 5.1, 0.6, 2.1, 0.95, "Radio link:\nLoRaWAN or BLE")
    box(ax, 7.75, 0.6, 2.1, 0.95, "Gateway")
    box(ax, 7.75, 2.9, 2.1, 0.95, "Decoder and\nalarm handling")
    arrow(ax, 2.2, 3.37, 2.6, 3.37)
    arrow(ax, 4.7, 3.37, 5.1, 3.37)
    ax.annotate("", xy=(1.15, 1.55), xytext=(6.15, 2.9),
                arrowprops=dict(arrowstyle="-|>", color="black",
                                lw=1.0,
                                connectionstyle="arc3,rad=0.12"))
    arrow(ax, 2.2, 1.07, 2.6, 1.07)
    arrow(ax, 4.7, 1.07, 5.1, 1.07)
    arrow(ax, 7.2, 1.2, 7.75, 1.2)
    ax.text(7.47, 1.3, "frame", fontsize=7, ha="center",
            style="italic")
    arrow(ax, 7.75, 0.85, 7.2, 0.85)
    ax.text(7.47, 0.42, "ack", fontsize=7, ha="center",
            style="italic")
    arrow(ax, 8.8, 1.55, 8.8, 2.9)
    save(fig, "reporting_architecture.png")


def airtime():
    fig, ax = plt.subplots(figsize=(WIDTH, 3.0))
    sizes = list(range(1, 223))
    styles = {7: "-", 9: "--", 12: ":"}
    for sf, ls in styles.items():
        xs = [s for s in sizes if s <= MAX_PAYLOAD[sf]]
        ys = [1000 * time_on_air(s + 13, sf) for s in xs]
        ax.plot(xs, ys, color="black", ls=ls, lw=1.2,
                label=f"SF{sf} (up to {MAX_PAYLOAD[sf]} B)")
        ax.plot(xs[-1], ys[-1], marker="|", color="black", ms=8)
    for b, label in ((8, "Alarm, binary"), (28, "13 features"),
                     (140, "Alarm, JSON")):
        ax.axvline(b, color="#808080", lw=0.8)
        ax.text(b + 2, 2600, label, fontsize=7.5, rotation=90,
                va="top", bbox=dict(fc="white", ec="none", pad=0.5))
    ax.set_yscale("log")
    ax.set_xlabel("Application payload (bytes)")
    ax.set_ylabel("Time on air (ms, log scale)")
    ax.legend(fontsize=7.5, frameon=False, loc="lower right")
    ax.set_ylim(40, 6000)
    clean(ax)
    save(fig, "lora_airtime.png")


def policies():
    rep = json.loads((RESULTS / "reporting.json").read_text())["results"]
    pols = list(NAMES)
    fig, (a, b) = plt.subplots(1, 2, figsize=(WIDTH, 3.0))
    ups = [rep[f"{p}|sf9|loss0.0"]["uplinks_per_day"] for p in pols]
    y = list(range(len(pols)))[::-1]
    a.barh(y, ups, color="#bfbfbf", edgecolor="black", height=0.6)
    a.set_xscale("log")
    a.set_xlim(1, 2000)
    for yy, v in zip(y, ups):
        a.text(v * 1.15, yy, f"{v:.1f}", va="center", fontsize=8)
    a.set_yticks(y, [NAMES[p] for p in pols], fontsize=7.5)
    a.set_title("Uplinks per day (log scale)", fontsize=9)
    for k, (loss, hatch) in enumerate(((0.0, ""), (0.3, "///"))):
        vals = [rep[f"{p}|sf9|loss{loss}"]["latency_p95_min"]
                for p in pols]
        b.barh([v + (0.15 if k == 0 else -0.15) for v in y], vals,
               color="white", hatch=hatch, edgecolor="black",
               height=0.3,
               label="No loss" if loss == 0 else "30% loss")
    b.set_yticks(y, ["" for _ in pols])
    b.set_title("Time to notification, 95th pct (min)", fontsize=9)
    b.legend(fontsize=7.5, frameon=False, loc="lower right")
    for ax in (a, b):
        clean(ax)
        ax.tick_params(axis="x", labelsize=8)
    save(fig, "reporting_policies.png")


def battery():
    e = json.loads((RESULTS / "payload_energy.json").read_text())
    en = e["energy"]
    pols = list(NAMES)
    fig, ax = plt.subplots(figsize=(WIDTH, 3.0))
    width = 0.25
    for k, (sf, hatch, fill) in enumerate(((7, "", "white"),
                                           (9, "///", "white"),
                                           (12, "", "#808080"))):
        vals = [en[f"{p}|sf{sf}"]["battery_days"] for p in pols]
        xs = [i + (k - 1) * width for i in range(len(pols))]
        ax.bar(xs, vals, width=width, color=fill, hatch=hatch,
               edgecolor="black", label=f"LoRaWAN SF{sf}")
    ax.axhline(en["baseline_days"], color="black", ls="--", lw=0.8)
    ax.text(3.45, en["baseline_days"] + 6, "No radio",
            fontsize=7.5, ha="right")
    ax.set_xticks(range(len(pols)), [NAMES[p] for p in pols],
                  fontsize=7.5)
    ax.set_ylabel("Battery life (days)")
    ax.set_ylim(0, 330)
    ax.legend(fontsize=7.5, frameon=False, ncol=3, loc="upper left")
    clean(ax)
    save(fig, "battery_by_policy.png")


if __name__ == "__main__":
    architecture()
    airtime()
    policies()
    battery()
    print("Figures written to", OUT)
