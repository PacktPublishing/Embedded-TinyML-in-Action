"""Experiment 1: training considerations for embedded anomaly detection.

Trains a first-candidate 32-8 autoencoder on healthy windows only and records:
  * the training and validation loss curves with early stopping
  * how the threshold percentile trades false alarms against detection
  * what happens when the healthy training data covers only part of the
    machine's operating range (load 0.8 and above)
"""

import numpy as np

from common import (THRESHOLD_PERCENTILE, arrays, build_autoencoder, evaluate,
                    keras_scores, load_soak, load_splits, save_json,
                    threshold_from, train_autoencoder)

SEED = 0
HIDDEN, BOTTLENECK = 32, 8

data, mean, scale = load_splits()
soak = load_soak(mean, scale)
train = data[(data.split == "train") & (data.fault == "none")]
val_healthy = data[(data.split == "val") & (data.fault == "none")]
test = data[data.split == "test"]

# ------------------------------------------------ 1. learning curve
model = build_autoencoder(HIDDEN, BOTTLENECK, SEED)
history = train_autoencoder(model, arrays(train), arrays(val_healthy), SEED, epochs=1000)
loss = history.history["loss"]
val_loss = history.history["val_loss"]
best_epoch = int(np.argmin(val_loss)) + 1
print(f"Epochs run: {len(loss)}, best epoch: {best_epoch}, "
      f"best validation loss: {min(val_loss):.4f}")

val_scores = keras_scores(model, arrays(val_healthy))
test_scores = keras_scores(model, arrays(test))
soak_scores = keras_scores(model, arrays(soak))

# ------------------------------------------------ 2. threshold percentile
percentiles = []
for p in (99.0, 99.5, 99.9, 100.0):
    threshold = threshold_from(val_scores, p)
    result = evaluate(test, test_scores, threshold, soak, soak_scores)
    percentiles.append({"percentile": p, **result})
    print(f"P{p:5.1f}: threshold {threshold:.3f}  unconfirmed/day "
          f"{result['unconfirmed_alarms_per_day']:.1f}  confirmed/day "
          f"{result['false_alarms_per_day']:.2f}  recall {result['recall']:.3f}  "
          f"mild {result['recall_by_severity']['mild']:.3f}")

# ------------------------------------------------ 3. operating-range coverage
narrow_train = train[train.load >= 0.8]
narrow_val = val_healthy[val_healthy.load >= 0.8]
narrow = build_autoencoder(HIDDEN, BOTTLENECK, SEED)
train_autoencoder(narrow, arrays(narrow_train), arrays(narrow_val), SEED, epochs=1000)
narrow_threshold = threshold_from(keras_scores(narrow, arrays(narrow_val)))
narrow_result = evaluate(test, keras_scores(narrow, arrays(test)), narrow_threshold,
                         soak, keras_scores(narrow, arrays(soak)))
full_result = evaluate(test, test_scores, threshold_from(val_scores), soak, soak_scores)

low_load = soak.load.to_numpy() < 0.7
narrow_soak = keras_scores(narrow, arrays(soak))
coverage = {
    "full_range": {"training_windows": int(len(train)), **full_result,
                   "low_load_flag_rate": float(np.mean(soak_scores[low_load] > threshold_from(val_scores)))},
    "high_load_only": {"training_windows": int(len(narrow_train)), **narrow_result,
                       "low_load_flag_rate": float(np.mean(narrow_soak[low_load] > narrow_threshold))},
}
for name, r in coverage.items():
    print(f"{name:15s} windows {r['training_windows']:6d}  confirmed/day "
          f"{r['false_alarms_per_day']:.2f}  unconfirmed/day {r['unconfirmed_alarms_per_day']:.1f}  "
          f"low-load flag rate {r['low_load_flag_rate']:.3f}  recall {r['recall']:.3f}")

model.save("autoencoder_32_8.keras")
save_json("training_experiment.json", {
    "config": {"hidden": HIDDEN, "bottleneck": BOTTLENECK, "seed": SEED,
               "parameters": int(model.count_params()),
               "threshold_percentile": THRESHOLD_PERCENTILE},
    "windows": {"train": int(len(train)), "validation_healthy": int(len(val_healthy)),
                "test": int(len(test)), "test_faulty": int((test.fault != "none").sum()),
                "soak": int(len(soak))},
    "learning_curve": {"loss": loss, "val_loss": val_loss, "best_epoch": best_epoch},
    "percentiles": percentiles,
    "coverage": coverage,
})
