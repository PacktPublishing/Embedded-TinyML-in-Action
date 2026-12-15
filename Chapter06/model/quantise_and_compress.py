"""Experiment 3: quantisation, pruning, and knowledge distillation.

Starts from the size selected by size_sweep.py and measures, for each
technique, the model size on the device and the effect on detection.
Every variant gets its own threshold from healthy validation windows,
exactly as it would before deployment.
"""

import json

import numpy as np
import tensorflow as tf

from common import (RESULTS, arrays, build_autoencoder, evaluate, gzip_size,
                    keras_scores, load_soak, load_splits, save_json,
                    threshold_from, tflite_scores, to_tflite, train_autoencoder)

sweep = json.loads((RESULTS / "size_sweep.json").read_text())
HIDDEN = sweep["selected"]["hidden"]
BOTTLENECK = sweep["selected"]["bottleneck"]
TEACHER = max(sweep["configs"], key=lambda r: r["val_f1"])
STUDENT = (4, BOTTLENECK)
SEED = 0

data, mean, scale = load_splits()
soak = load_soak(mean, scale)
train = data[(data.split == "train") & (data.fault == "none")]
val_healthy = data[(data.split == "val") & (data.fault == "none")]
test = data[data.split == "test"]
X_train, X_val, X_test, X_soak = arrays(train), arrays(val_healthy), arrays(test), arrays(soak)


def assess_keras(model):
    threshold = threshold_from(keras_scores(model, X_val))
    return evaluate(test, keras_scores(model, X_test), threshold,
                    soak, keras_scores(model, X_soak))


def assess_tflite(blob, threshold=None):
    if threshold is None:
        threshold = threshold_from(tflite_scores(blob, X_val))
    return evaluate(test, tflite_scores(blob, X_test), threshold,
                    soak, tflite_scores(blob, X_soak))


def brief(r):
    return (f"F1 {r['f1']:.3f} AUC {r['auc']:.3f} recall {r['recall']:.3f} "
            f"FA/day {r['false_alarms_per_day']:.2f}")


# ------------------------------------------------ deployed float model
deployed = build_autoencoder(HIDDEN, BOTTLENECK, SEED, name="deployed")
train_autoencoder(deployed, X_train, X_val, SEED)
deployed.save("deployed_autoencoder.keras")
float_reference = assess_keras(deployed)
float_threshold = float_reference["threshold"]
print(f"Deployed {HIDDEN}-{BOTTLENECK} ({deployed.count_params()} parameters): {brief(float_reference)}")

# ------------------------------------------------ quantisation
quantisation = {}
blobs = {}
for mode in ("float32", "dynamic_range", "int8"):
    blob = to_tflite(deployed, mode, X_train)
    blobs[mode] = blob
    quantisation[mode] = {"bytes": len(blob), **assess_tflite(blob)}
    print(f"{mode:14s} {len(blob):6d} bytes  {brief(quantisation[mode])}")

int8_scores = tflite_scores(blobs["int8"], X_test)
float_scores = keras_scores(deployed, X_test)
int8_threshold = quantisation["int8"]["threshold"]
quantisation["int8_with_float_threshold"] = assess_tflite(blobs["int8"], float_threshold)
quantisation["agreement"] = {
    "decision_agreement": float(np.mean((float_scores > float_threshold) ==
                                        (int8_scores > int8_threshold))),
    "median_relative_score_difference": float(np.median(
        np.abs(int8_scores - float_scores) / np.maximum(float_scores, 1e-6))),
    "float_threshold": float_threshold,
    "int8_threshold": int8_threshold,
}
print("INT8 with the float threshold:", brief(quantisation["int8_with_float_threshold"]),
      f"unconfirmed/day {quantisation['int8_with_float_threshold']['unconfirmed_alarms_per_day']:.1f}"
      f" vs recalibrated {quantisation['int8']['unconfirmed_alarms_per_day']:.1f}")
(open("deployed_autoencoder_int8.tflite", "wb")).write(blobs["int8"])
(open("deployed_autoencoder_float32.tflite", "wb")).write(blobs["float32"])


# ------------------------------------------------ magnitude (unstructured) pruning
class KeepPruned(tf.keras.callbacks.Callback):
    """Re-applies the pruning masks after each training step."""

    def __init__(self, masks):
        super().__init__()
        self.masks = masks

    def on_train_batch_end(self, batch, logs=None):
        for layer, mask in self.masks:
            kernel, bias = layer.get_weights()
            layer.set_weights([kernel * mask, bias])


def magnitude_prune(model, sparsity):
    """Zeroes the smallest weights across all layers."""
    dense = [layer for layer in model.layers
             if layer.get_weights()]
    magnitudes = np.concatenate(
        [np.abs(l.get_weights()[0]).ravel() for l in dense])
    cutoff = np.quantile(magnitudes, sparsity)
    masks = []
    for layer in dense:
        kernel, bias = layer.get_weights()
        mask = (np.abs(kernel) > cutoff).astype(np.float32)
        layer.set_weights([kernel * mask, bias])
        masks.append((layer, mask))
    return masks


pruning = {}
for sparsity in (0.5, 0.75, 0.9):
    pruned = tf.keras.models.clone_model(deployed)
    pruned.set_weights(deployed.get_weights())
    masks = magnitude_prune(pruned, sparsity)
    train_autoencoder(pruned, X_train, X_val, SEED, epochs=60, patience=10,
                      callbacks=[KeepPruned(masks)], lr=0.001)
    kernels = np.concatenate([l.get_weights()[0].ravel() for l, _ in masks])
    blob = to_tflite(pruned, "int8", X_train)
    pruning[f"{int(sparsity * 100)}%"] = {
        "measured_sparsity": float(np.mean(kernels == 0.0)),
        "int8_bytes": len(blob),
        "int8_gzip_bytes": gzip_size(blob),
        **assess_tflite(blob),
    }
    print(f"pruned {sparsity:.0%}: {len(blob)} bytes (gzip {gzip_size(blob)})  {brief(pruning[f'{int(sparsity * 100)}%'])}")
pruning["unpruned"] = {"measured_sparsity": 0.0, "int8_bytes": len(blobs["int8"]),
                       "int8_gzip_bytes": gzip_size(blobs["int8"]), **quantisation["int8"]}


# ------------------------------------------------ structured pruning (remove neurons)
def neuron_prune(model, keep):
    """Keeps the `keep` strongest neurons per hidden layer."""
    w = [layer.get_weights() for layer in model.layers]
    small = build_autoencoder(keep, BOTTLENECK, SEED,
                              name=f"structured_{keep}")
    # Importance: incoming times outgoing weight norm.
    enc = (np.linalg.norm(w[0][0], axis=0)
           * np.linalg.norm(w[1][0], axis=1))
    e_idx = np.sort(np.argsort(enc)[-keep:])
    dec = (np.linalg.norm(w[2][0], axis=0)
           * np.linalg.norm(w[3][0], axis=1))
    d_idx = np.sort(np.argsort(dec)[-keep:])
    small.layers[0].set_weights(
        [w[0][0][:, e_idx], w[0][1][e_idx]])
    small.layers[1].set_weights([w[1][0][e_idx, :], w[1][1]])
    small.layers[2].set_weights(
        [w[2][0][:, d_idx], w[2][1][d_idx]])
    small.layers[3].set_weights([w[3][0][d_idx, :], w[3][1]])
    return small


wide = build_autoencoder(32, BOTTLENECK, SEED, name="wide")
train_autoencoder(wide, X_train, X_val, SEED)
wide_blob = to_tflite(wide, "int8", X_train)
structured = {"32 (starting model)": {"parameters": int(wide.count_params()),
                                      "int8_bytes": len(wide_blob), **assess_tflite(wide_blob)}}
print(f"structured start 32-{BOTTLENECK}: {len(wide_blob)} bytes  {brief(structured['32 (starting model)'])}")
for keep in (16, 8):
    small = neuron_prune(wide, keep)
    before = assess_keras(small)
    train_autoencoder(small, X_train, X_val, SEED, epochs=60, patience=10, lr=0.001)
    blob = to_tflite(small, "int8", X_train)
    scratch = build_autoencoder(keep, BOTTLENECK, SEED)
    train_autoencoder(scratch, X_train, X_val, SEED)
    scratch_blob = to_tflite(scratch, "int8", X_train)
    structured[str(keep)] = {
        "parameters": int(small.count_params()),
        "int8_bytes": len(blob),
        "before_fine_tuning_f1": before["f1"],
        **assess_tflite(blob),
        "trained_from_scratch": {"int8_bytes": len(scratch_blob), **assess_tflite(scratch_blob)},
    }
    print(f"structured {keep}-{BOTTLENECK}: {len(blob)} bytes  before fine-tune F1 {before['f1']:.3f}  "
          f"after {brief(structured[str(keep)])}  scratch {brief(structured[str(keep)]['trained_from_scratch'])}")


# ------------------------------------------------ larger model for the device benchmark
large = build_autoencoder(64, 6, SEED, name="large")
train_autoencoder(large, X_train, X_val, SEED)
large_blob = to_tflite(large, "int8", X_train)
(open("large_autoencoder_int8.tflite", "wb")).write(large_blob)
device_comparison = {"hidden": 64, "bottleneck": 6, "parameters": int(large.count_params()),
                     "int8_bytes": len(large_blob), **assess_tflite(large_blob)}
print(f"large 64-6 INT8: {len(large_blob)} bytes  {brief(device_comparison)}")


# ------------------------------------------------ knowledge distillation
teacher = build_autoencoder(TEACHER["hidden"], TEACHER["bottleneck"], SEED, name="teacher")
train_autoencoder(teacher, X_train, X_val, SEED)
teacher_result = assess_keras(teacher)
print(f"teacher {TEACHER['hidden']}-{TEACHER['bottleneck']}: {brief(teacher_result)}")

rng = np.random.default_rng(SEED)
noisy_train = X_train + rng.normal(0.0, 0.3, X_train.shape).astype(np.float32)
noisy_val = X_val + rng.normal(0.0, 0.3, X_val.shape).astype(np.float32)
# Clean windows: half input, half teacher output. Perturbed windows: teacher output.
distil_x = np.concatenate([X_train, noisy_train])
distil_y = np.concatenate([0.5 * X_train + 0.5 * teacher.predict(X_train, verbose=0),
                           teacher.predict(noisy_train, verbose=0)])
distil_vx = np.concatenate([X_val, noisy_val])
distil_vy = np.concatenate([0.5 * X_val + 0.5 * teacher.predict(X_val, verbose=0),
                            teacher.predict(noisy_val, verbose=0)])

distillation = {"teacher": {"hidden": TEACHER["hidden"], "bottleneck": TEACHER["bottleneck"],
                            "parameters": int(teacher.count_params()), **teacher_result},
                "student": {"hidden": STUDENT[0], "bottleneck": STUDENT[1]},
                "direct": [], "distilled": []}
for seed in range(5):
    direct = build_autoencoder(*STUDENT, seed)
    train_autoencoder(direct, X_train, X_val, seed)
    distilled = build_autoencoder(*STUDENT, seed)
    train_autoencoder(distilled, distil_x, distil_vx, seed, y_train=distil_y, y_val=distil_vy)
    distillation["direct"].append(assess_keras(direct))
    distillation["distilled"].append(assess_keras(distilled))
    print(f"student seed {seed}: direct {brief(distillation['direct'][-1])} | "
          f"distilled {brief(distillation['distilled'][-1])}")
distillation["student"]["parameters"] = int(direct.count_params())
for key in ("direct", "distilled"):
    runs = distillation[key]
    distillation[f"{key}_mean"] = {m: float(np.mean([r[m] for r in runs]))
                                   for m in ("f1", "auc", "recall", "false_alarms_per_day")}
    distillation[f"{key}_mean"]["f1_std"] = float(np.std([r["f1"] for r in runs]))
    distillation[f"{key}_mean"]["mild_recall"] = float(np.mean(
        [r["recall_by_severity"]["mild"] for r in runs]))
print("direct mean", distillation["direct_mean"])
print("distilled mean", distillation["distilled_mean"])

save_json("compression.json", {
    "deployed": {"hidden": HIDDEN, "bottleneck": BOTTLENECK,
                 "parameters": int(deployed.count_params()), "keras_float": float_reference},
    "quantisation": quantisation,
    "magnitude_pruning": pruning,
    "structured_pruning": structured,
    "distillation": distillation,
    "device_comparison": device_comparison,
})
