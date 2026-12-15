"""Train, quantise, and evaluate the Chapter 7 fault/anomaly classifier.

Reads the window dataset produced by tools/cold_room_lab, trains a small
7-16-8-3 dense classifier, converts it to a fully INT8 TensorFlow Lite model,
and writes everything the firmware and the host evaluation need.
"""

from pathlib import Path
import json

import numpy as np
import pandas as pd
import tensorflow as tf
from sklearn.metrics import confusion_matrix
from sklearn.model_selection import GroupShuffleSplit

ROOT = Path(__file__).parent
SEED = 42
CLASSES = ["normal", "sensor_fault", "environmental_anomaly"]
FEATURES = [
    "invalid_fraction",
    "disagreement_c",
    "disagreement_std_c",
    "slope_c_per_window",
    "max_step_c",
    "activity_ratio",
    "level_deviation_c",
]

tf.keras.utils.set_random_seed(SEED)

data = pd.read_csv(ROOT / "window_dataset.csv")
X = data[FEATURES].to_numpy(dtype=np.float32)
y = data["label"].to_numpy(dtype=np.int64)
groups = data["episode"].to_numpy()

# Split by episode so windows from one run never appear in two splits.
outer = GroupShuffleSplit(n_splits=1, test_size=0.15, random_state=SEED)
train_val_idx, test_idx = next(outer.split(X, y, groups))
inner = GroupShuffleSplit(n_splits=1, test_size=0.1765, random_state=SEED)
tr, va = next(inner.split(X[train_val_idx], y[train_val_idx], groups[train_val_idx]))
train_idx, val_idx = train_val_idx[tr], train_val_idx[va]

mean = X[train_idx].mean(axis=0)
scale = X[train_idx].std(axis=0)
scale[scale < 1e-6] = 1.0


def standardise(values):
    return ((values - mean) / scale).astype(np.float32)


X_train, X_val, X_test = standardise(X[train_idx]), standardise(X[val_idx]), standardise(X[test_idx])
y_train, y_val, y_test = y[train_idx], y[val_idx], y[test_idx]

counts = np.bincount(y_train, minlength=3)
class_weight = {i: float(len(y_train) / (3 * counts[i])) for i in range(3)}

model = tf.keras.Sequential([
    tf.keras.layers.Input(shape=(len(FEATURES),)),
    tf.keras.layers.Dense(16, activation="relu"),
    tf.keras.layers.Dense(8, activation="relu"),
    tf.keras.layers.Dense(3, activation="softmax"),
])
model.compile(optimizer=tf.keras.optimizers.Adam(0.003),
              loss="sparse_categorical_crossentropy",
              metrics=["accuracy"])
history = model.fit(
    X_train, y_train,
    validation_data=(X_val, y_val),
    epochs=80, batch_size=128, verbose=0,
    class_weight=class_weight,
    callbacks=[tf.keras.callbacks.EarlyStopping(patience=10, restore_best_weights=True)],
)
print("Epochs completed:", len(history.history["loss"]))
model.save(ROOT / "fault_classifier.keras")

# ---------------------------------------------------------------- INT8


def representative_dataset():
    rng = np.random.default_rng(SEED)
    for i in rng.choice(len(X_train), size=min(1000, len(X_train)), replace=False):
        yield [X_train[i:i + 1]]


converter = tf.lite.TFLiteConverter.from_keras_model(model)
converter.optimizations = [tf.lite.Optimize.DEFAULT]
converter.representative_dataset = representative_dataset
converter.target_spec.supported_ops = [tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
converter.inference_input_type = tf.int8
converter.inference_output_type = tf.int8
# Recent converters give each dense-layer output neuron its own weight scale
# (per-channel). The TensorFlow Lite Micro release used by the firmware applies
# one scale per fully connected layer, so request per-tensor weights to keep the
# ESP32 results identical to the results measured here.
converter._experimental_disable_per_channel_quantization_for_dense_layers = True
tflite_model = converter.convert()
(ROOT / "fault_classifier_int8.tflite").write_bytes(tflite_model)

interpreter = tf.lite.Interpreter(model_content=tflite_model)
interpreter.allocate_tensors()
inp = interpreter.get_input_details()[0]
out = interpreter.get_output_details()[0]
in_scale, in_zero = inp["quantization"]
out_scale, out_zero = out["quantization"]


def int8_predict(values):
    probs = np.zeros((len(values), 3), dtype=np.float32)
    for i, row in enumerate(values):
        q = np.clip(np.round(row / in_scale + in_zero), -128, 127).astype(np.int8)
        interpreter.set_tensor(inp["index"], q.reshape(1, -1))
        interpreter.invoke()
        raw = interpreter.get_tensor(out["index"])[0].astype(np.float32)
        probs[i] = (raw - out_zero) * out_scale
    return probs


float_pred = model.predict(X_test, verbose=0).argmax(axis=1)
int8_probs = int8_predict(X_test)
int8_pred = int8_probs.argmax(axis=1)


def report(name, pred):
    cm = confusion_matrix(y_test, pred, labels=[0, 1, 2])
    acc = float((pred == y_test).mean())
    recall = (cm.diagonal() / cm.sum(axis=1)).tolist()
    precision = (cm.diagonal() / np.maximum(cm.sum(axis=0), 1)).tolist()
    print(f"\n{name} accuracy: {acc:.4f}")
    print("confusion matrix (rows = truth, columns = prediction):")
    for label, row in zip(CLASSES, cm):
        print(f"  {label:22s}", row)
    return {"accuracy": acc, "confusion_matrix": cm.tolist(),
            "recall": recall, "precision": precision}


float_report = report("Float", float_pred)
int8_report = report("INT8", int8_pred)
agreement = float((float_pred == int8_pred).mean())
print(f"\nFloat/INT8 agreement on test windows: {agreement:.4f}")
print("TFLite model size:", len(tflite_model), "bytes")
print("Trainable parameters:", model.count_params())

metadata = {
    "seed": SEED,
    "features": FEATURES,
    "classes": CLASSES,
    "scaler_mean": mean.tolist(),
    "scaler_scale": scale.tolist(),
    "windows": {"train": int(len(train_idx)), "validation": int(len(val_idx)), "test": int(len(test_idx))},
    "model_parameters": int(model.count_params()),
    "int8_model_size_bytes": len(tflite_model),
    "int8_input_scale": float(in_scale),
    "int8_input_zero_point": int(in_zero),
    "int8_output_scale": float(out_scale),
    "int8_output_zero_point": int(out_zero),
    "float_test": float_report,
    "int8_test": int8_report,
    "float_int8_agreement": agreement,
}
(ROOT / "training_metadata.json").write_text(json.dumps(metadata, indent=2))

# Float weights for the host-side closed-loop evaluation tool.
lines = [str(len(FEATURES)), " ".join(f"{v:.9g}" for v in mean), " ".join(f"{v:.9g}" for v in scale)]
dense = [layer for layer in model.layers if isinstance(layer, tf.keras.layers.Dense)]
lines.append(str(len(dense)))
for layer in dense:
    w, b = layer.get_weights()
    act = layer.activation.__name__
    lines.append(f"{w.shape[0]} {w.shape[1]} {act}")
    lines.append(" ".join(f"{v:.9g}" for v in w.reshape(-1)))
    lines.append(" ".join(f"{v:.9g}" for v in b))
(ROOT / "float_model.txt").write_text("\n".join(lines) + "\n")
print("Wrote training_metadata.json, fault_classifier_int8.tflite, float_model.txt")
