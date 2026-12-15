"""Trains the deployed autoencoder design with three seeds to show how
much detection varies between training runs."""

from common import (CONDITIONS, build_autoencoder, evaluate,
                    keras_scores, load, save_json, scaled,
                    threshold_from, train_autoencoder)

HIDDEN, BOTTLENECK = 32, 6


def main():
    data, mean, scale = load()
    x = {s: scaled(data[data.split == s], mean, scale)
         for s in ("train", "validation", "test")}
    test = data[data.split == "test"]
    runs = []
    for seed in (1, 2, 3):
        model = build_autoencoder(HIDDEN, BOTTLENECK, seed)
        history = train_autoencoder(model, x["train"], x["validation"],
                                    seed, epochs=2000, patience=60,
                                    lr=0.001)
        threshold = threshold_from(keras_scores(model, x["validation"]))
        result = evaluate(test, keras_scores(model, x["test"]) > threshold)
        runs.append({"seed": seed,
                     "epochs": len(history.history["loss"]),
                     "threshold": threshold, **result})
        print(seed, result["false_alarms_per_day"],
              {c: result[c]["detected"] for c in CONDITIONS}, flush=True)
    save_json("seed_check.json", {"hidden": HIDDEN,
                                  "bottleneck": BOTTLENECK,
                                  "runs": runs})


if __name__ == "__main__":
    main()
