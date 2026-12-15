"""Trains the deployed autoencoder, converts it to INT8, and evaluates
the float32 and INT8 versions alone and combined with the range
threshold. Writes results/autoencoder.json and the deployed models."""

import numpy as np

from classic_detectors import range_alarm, range_limits
from common import (CONDITIONS, ROOT, build_autoencoder, confirm,
                    evaluate, keras_scores, load, save_json, scaled,
                    threshold_from, tflite_scores, to_tflite_float,
                    to_tflite_int8, train_autoencoder)

HIDDEN, BOTTLENECK, SEED = 32, 6, 1


def main():
    data, mean, scale = load()
    frames = {s: data[data.split == s]
              for s in ("train", "validation", "test")}
    x = {s: scaled(f, mean, scale) for s, f in frames.items()}
    test = frames["test"]

    model = build_autoencoder(HIDDEN, BOTTLENECK, SEED)
    history = train_autoencoder(model, x["train"], x["validation"],
                                SEED, epochs=2000, patience=60,
                                lr=0.001)
    model.save(ROOT / "greenhouse_autoencoder.keras")

    float_blob = to_tflite_float(model)
    int8_blob = to_tflite_int8(model, x["train"])
    (ROOT / "greenhouse_autoencoder_float32.tflite").write_bytes(
        float_blob)
    (ROOT / "greenhouse_autoencoder_int8.tflite").write_bytes(int8_blob)

    versions = {}
    limits = range_limits(frames["train"])
    rule = range_alarm(test, limits)
    for name, scorer in (
            ("float32", lambda v: keras_scores(model, v)),
            ("int8", lambda v: tflite_scores(int8_blob, v))):
        threshold = threshold_from(scorer(x["validation"]))
        scores = scorer(x["test"])
        alarm = scores > threshold
        versions[name] = {
            "threshold": threshold,
            "alone": evaluate(test, alarm),
            "with_range_threshold": evaluate(test, alarm | rule),
            "_alarm": confirm(alarm, test.episode.values),
        }

    agreement = float(np.mean(versions["float32"]["_alarm"] ==
                              versions["int8"]["_alarm"]))
    for v in versions.values():
        v.pop("_alarm")

    result = {
        "hidden": HIDDEN, "bottleneck": BOTTLENECK, "seed": SEED,
        "parameters": int(model.count_params()),
        "epochs": len(history.history["loss"]),
        "best_val_loss": float(min(history.history["val_loss"])),
        "float32_tflite_bytes": len(float_blob),
        "int8_tflite_bytes": len(int8_blob),
        "confirmed_decision_agreement": agreement,
        "scaler_mean": mean.tolist(), "scaler_scale": scale.tolist(),
        "range_limits": limits, **versions,
    }
    save_json("autoencoder.json", result)
    for name in versions:
        for mode in ("alone", "with_range_threshold"):
            r = versions[name][mode]
            print(name, mode, round(r["false_alarms_per_day"], 3),
                  {c: (r[c]["detected"], r[c]["median_delay_min"])
                   for c in CONDITIONS})
    print("bytes", len(float_blob), len(int8_blob), "agreement",
          agreement)


if __name__ == "__main__":
    main()
