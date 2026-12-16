"""Experiment 1: window-level accuracy against episode-level results.

Scores every Chapter 5 detector on the 136,600 test windows and reports
the usual classification metrics next to the measures Chapter 5 used:
faults detected, delay, and false alarms per day.
"""

import numpy as np
from sklearn.tree import DecisionTreeClassifier

from common import ch5, classic, save_json


def window_metrics(label, raw_alarm, episodes):
    alarm = ch5.confirm(raw_alarm, episodes)
    y = label.astype(bool)
    tp = int(np.sum(alarm & y))
    fp = int(np.sum(alarm & ~y))
    fn = int(np.sum(~alarm & y))
    tn = int(np.sum(~alarm & ~y))
    precision = tp / (tp + fp) if tp + fp else 0.0
    recall = tp / (tp + fn) if tp + fn else 0.0
    f1 = (2 * precision * recall / (precision + recall)
          if precision + recall else 0.0)
    return {"accuracy": (tp + tn) / len(y),
            "precision": precision, "recall": recall, "f1": f1,
            "tp": tp, "fp": fp, "fn": fn, "tn": tn}


def main():
    data, mean, scale = ch5.load()
    train = data[data.split == "train"]
    val = data[data.split == "validation"]
    faults = data[data.split == "fault_train"]
    test = data[data.split == "test"]
    xs = {k: ch5.scaled(f, mean, scale)
          for k, f in (("train", train), ("val", val), ("test", test))}

    limits = classic.range_limits(train)
    rng = classic.range_alarm(test, limits)
    zthr = ch5.threshold_from(classic.zscores(val))
    zs = classic.zscores(test) > zthr
    x = np.vstack([xs["train"], ch5.scaled(faults, mean, scale)])
    y = np.r_[np.zeros(len(train)), faults.label.values]
    tree = DecisionTreeClassifier(max_depth=4, class_weight="balanced",
                                  random_state=0).fit(x, y)
    tr = tree.predict(xs["test"]) == 1
    blob = (ch5.ROOT / "greenhouse_autoencoder_int8.tflite").read_bytes()
    athr = ch5.threshold_from(ch5.tflite_scores(blob, xs["val"]))
    ae = ch5.tflite_scores(blob, xs["test"]) > athr

    detectors = {
        "Always normal": np.zeros(len(test), dtype=bool),
        "Range threshold": rng,
        "Rolling z-score": zs,
        "Decision tree (depth 4)": tr,
        "Autoencoder (INT8)": ae,
        "Range threshold + autoencoder": rng | ae,
    }
    out = {"test_windows": int(len(test)),
           "anomalous_windows": int(test.label.sum()),
           "detectors": {}}
    for name, alarm in detectors.items():
        confirmed = ch5.confirm(alarm, test.episode.values)
        per_fault = {}
        for c in ch5.CONDITIONS:
            mask = (test.condition.values == c) & \
                (test.label.values == 1)
            per_fault[c] = float(confirmed[mask].mean())
        out["detectors"][name] = {
            "window": window_metrics(test.label.values, alarm,
                                     test.episode.values),
            "window_recall_by_fault": per_fault,
            "episode": ch5.evaluate(test, alarm),
        }
        w = out["detectors"][name]["window"]
        e = out["detectors"][name]["episode"]
        print(f"{name:32s} acc {w['accuracy']:.4f} f1 {w['f1']:.3f} "
              f"FA/day {e['false_alarms_per_day']:.3f} " +
              " ".join(f"{e[c]['detected']}/{e[c]['episodes']}"
                       for c in ch5.CONDITIONS))
    save_json("window_metrics.json", out)


if __name__ == "__main__":
    main()
