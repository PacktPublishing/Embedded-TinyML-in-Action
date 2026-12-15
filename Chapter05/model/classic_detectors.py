"""Range threshold, rolling z-score, and decision tree detectors.

Each detector is defined exactly as the firmware implements it, so the
results in results/classic_detectors.json describe the deployed code.
"""

import numpy as np
from sklearn.tree import DecisionTreeClassifier

from common import (CONDITIONS, evaluate, load, save_json, scaled,
                    threshold_from)

Z_ALPHA = 1.0 / 12.0        # EWMA weight: about one hour of windows
Z_WARMUP = 12


def range_limits(train):
    """Normal operating range seen in the training data."""
    return {
        "t_mean": [float(train.t_mean.min()), float(train.t_mean.max())],
        "rh_mean": [float(train.rh_mean.min()),
                    float(train.rh_mean.max())],
    }


def range_alarm(frame, limits):
    t, rh = limits["t_mean"], limits["rh_mean"]
    return ((frame.t_mean < t[0]) | (frame.t_mean > t[1]) |
            (frame.rh_mean < rh[0]) | (frame.rh_mean > rh[1])).values


def zscores(frame):
    """Largest |z| of t_mean and rh_mean against an exponentially
    weighted running mean and variance, reset for each episode."""
    out = np.zeros(len(frame), dtype=np.float32)
    last = None
    for i, (ep, t, rh) in enumerate(zip(frame.episode.values,
                                        frame.t_mean.values,
                                        frame.rh_mean.values)):
        x = np.array([t, rh], dtype=np.float64)
        if ep != last:
            mean, var, n, last = x.copy(), np.array([0.25, 1.0]), 0, ep
        if n >= Z_WARMUP:
            out[i] = np.max(np.abs(x - mean) / np.sqrt(var))
        delta = x - mean
        mean = mean + Z_ALPHA * delta
        var = (1 - Z_ALPHA) * (var + Z_ALPHA * delta * delta)
        n += 1
    return out


def main():
    data, mean, scale = load()
    train = data[data.split == "train"]
    val = data[data.split == "validation"]
    faults = data[data.split == "fault_train"]
    test = data[data.split == "test"]
    results = {}

    limits = range_limits(train)
    results["range_threshold"] = {
        "limits": limits, **evaluate(test, range_alarm(test, limits))}

    z_threshold = threshold_from(zscores(val))
    results["rolling_zscore"] = {
        "threshold": z_threshold,
        **evaluate(test, zscores(test) > z_threshold)}

    x = np.vstack([scaled(train, mean, scale),
                   scaled(faults, mean, scale)])
    y = np.r_[np.zeros(len(train)), faults.label.values]
    trees = {}
    for depth in (3, 4, 5, 6, 8):
        for unseen in (None, "irrigation_missed"):
            keep = np.ones(len(y), dtype=bool)
            if unseen:
                keep[len(train):] = faults.condition.values != unseen
            tree = DecisionTreeClassifier(max_depth=depth,
                                          class_weight="balanced",
                                          random_state=0)
            tree.fit(x[keep], y[keep])
            key = f"depth_{depth}" + (f"_without_{unseen}"
                                      if unseen else "")
            trees[key] = {
                "leaves": int(tree.get_n_leaves()),
                "nodes": int(tree.tree_.node_count),
                **evaluate(test,
                           tree.predict(scaled(test, mean, scale)) == 1),
            }
    results["decision_tree"] = trees
    save_json("classic_detectors.json", results)

    def line(name, r):
        cells = [f"{r[c]['detected']}/{r[c]['episodes']}"
                 f" ({r[c]['median_delay_min']})" for c in CONDITIONS]
        print(f"{name:36s} FA/day {r['false_alarms_per_day']:.3f}  "
              + "  ".join(cells))

    line("range threshold", results["range_threshold"])
    line("rolling z-score", results["rolling_zscore"])
    for k, r in trees.items():
        line(f"tree {k} ({r['leaves']} leaves)", r)


if __name__ == "__main__":
    main()
