"""Experiment 4: what a longer sampling period costs in detection.

For sampling periods of 30, 60, 120, and 240 seconds (strides 1, 2, 4,
and 8 of the simulator's 30-second step), the range threshold and the
INT8 autoencoder are rebuilt from that period's own normal data, with
the Chapter 5 recipe and seed, and evaluated on that period's test set.
The 30-second results use the deployed Chapter 5 model.

Run tools/sampling_lab first to create data/windows_stride<k>.csv.
"""

import sys

import numpy as np
import pandas as pd

from common import ROOT, ch5, classic, save_json

STRIDES = (1, 2, 4, 8)


def load(stride):
    data = pd.read_csv(ROOT / "data" / f"windows_stride{stride}.csv")
    train = data[data.split == "train"]
    mean = train[ch5.FEATURES].to_numpy(np.float32).mean(axis=0)
    scale = train[ch5.FEATURES].to_numpy(np.float32).std(axis=0)
    scale[scale < 1e-6] = 1.0
    return data, mean.astype(np.float32), scale.astype(np.float32)


def evaluate(test, alarm, stride):
    # Chapter 5 counts days from the number of windows; a window
    # now starts every 5 * stride minutes.
    ch5.WINDOWS_PER_DAY = 288 // stride
    try:
        return ch5.evaluate(test, alarm)
    finally:
        ch5.WINDOWS_PER_DAY = 288


def run(stride):
    data, mean, scale = load(stride)
    frames = {s: data[data.split == s]
              for s in ("train", "validation", "test")}
    x = {s: ch5.scaled(f, mean, scale) for s, f in frames.items()}
    test = frames["test"]
    if stride == 1:
        blob = (ch5.ROOT / "greenhouse_autoencoder_int8.tflite"
                ).read_bytes()
        epochs = None
    else:
        model = ch5.build_autoencoder(32, 6, 1)
        hist = ch5.train_autoencoder(model, x["train"],
                                     x["validation"], 1,
                                     epochs=2000, patience=60,
                                     lr=0.001)
        blob = ch5.to_tflite_int8(model, x["train"])
        epochs = len(hist.history["loss"])
        (ROOT / "data" / f"autoencoder_stride{stride}_int8.tflite"
         ).write_bytes(blob)
    thr = ch5.threshold_from(ch5.tflite_scores(blob, x["validation"]))
    ae = ch5.tflite_scores(blob, x["test"]) > thr
    limits = classic.range_limits(frames["train"])
    rng = classic.range_alarm(test, limits)
    return {
        "sample_seconds": 30 * stride,
        "window_minutes": 10 * stride,
        "hop_minutes": 5 * stride,
        "train_windows": int(len(frames["train"])),
        "test_windows": int(len(test)),
        "epochs": epochs,
        "autoencoder_threshold": thr,
        "range_limits": limits,
        "range_threshold": evaluate(test, rng, stride),
        "autoencoder": evaluate(test, ae, stride),
        "combined": evaluate(test, rng | ae, stride),
    }


def main():
    strides = [int(s) for s in sys.argv[1:]] or STRIDES
    for s in strides:
        r = run(s)
        save_json(f"sampling_stride{s}.json", r)
        c = r["combined"]
        print(s, r["epochs"], round(c["false_alarms_per_day"], 3),
              {k: (c[k]["detected"], c[k]["episodes"],
                   c[k]["median_delay_min"]) for k in ch5.CONDITIONS},
              flush=True)


if __name__ == "__main__":
    main()
