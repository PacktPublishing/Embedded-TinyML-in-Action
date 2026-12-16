"""Experiment 4: how the detector's settings drive radio traffic.

Every false alarm becomes two confirmed uplinks (raised and cleared),
so the threshold and the confirmation rule set the communication cost
as much as the reporting policy does. For three autoencoder threshold
percentiles and three confirmation lengths, the script reports the
alarm frames per day on normal episodes, the faults detected, and the
median delay to alarm, for the combined range and autoencoder monitor.
"""

import json

import numpy as np

from common import RESULTS, ch5, classic


def main():
    data, mean, scale = ch5.load()
    train = data[data.split == "train"]
    test = data[data.split == "test"]
    x = {s: ch5.scaled(data[data.split == s], mean, scale)
         for s in ("validation", "test")}
    blob = (ch5.ROOT / "greenhouse_autoencoder_int8.tflite"
            ).read_bytes()
    val_scores = ch5.tflite_scores(blob, x["validation"])
    test_scores = ch5.tflite_scores(blob, x["test"])
    rng = classic.range_alarm(test, classic.range_limits(train))
    out = {}
    for pct in (99.0, 99.5, 99.9):
        thr = float(np.percentile(val_scores, pct))
        raw = (test_scores > thr) | rng
        for windows in (1, 2, 3):
            res = _evaluate(test, raw, windows)
            found = sum(res[c]["detected"] for c in ch5.CONDITIONS)
            delays = [res[c]["median_delay_min"]
                      for c in ch5.CONDITIONS
                      if res[c]["median_delay_min"] is not None]
            key = f"p{pct}|confirm{windows}"
            out[key] = {"threshold": thr,
                        "false_alarms_per_day":
                            res["false_alarms_per_day"],
                        # Raised and cleared, per false alarm.
                        "alarm_frames_per_day":
                            2 * res["false_alarms_per_day"],
                        "faults_detected": found,
                        "per_fault": {c: res[c]
                                      for c in ch5.CONDITIONS},
                        "median_delays_min": delays}
            print(key, round(res["false_alarms_per_day"], 3),
                  found,
                  {c: (res[c]["detected"], res[c]["median_delay_min"])
                   for c in ch5.CONDITIONS}, flush=True)
    (RESULTS / "detection_vs_traffic.json").write_text(
        json.dumps(out, indent=2))


def _evaluate(test, raw, windows):
    """Chapter 5's evaluation with a chosen confirmation length."""
    original = ch5.confirm
    ch5.confirm = lambda a, e, w=windows: original(a, e, w)
    try:
        return ch5.evaluate(test, raw)
    finally:
        ch5.confirm = original


if __name__ == "__main__":
    main()
