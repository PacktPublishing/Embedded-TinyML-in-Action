"""Shared helpers for the Chapter 6 training and optimisation experiments.

The dataset comes from tools/vibration_lab, which runs the same simulator and
streaming feature code as the ESP32 firmware.
"""

from pathlib import Path
import gzip
import json

import numpy as np
import pandas as pd
import tensorflow as tf
from sklearn.metrics import roc_auc_score

# Small dense models train fastest on one thread; run experiments in parallel
# processes instead.
tf.config.threading.set_intra_op_parallelism_threads(1)
tf.config.threading.set_inter_op_parallelism_threads(1)

ROOT = Path(__file__).parent
RESULTS = ROOT / "results"
FIGURES = ROOT / "figures"
RESULTS.mkdir(exist_ok=True)
FIGURES.mkdir(exist_ok=True)

SEED = 42
FEATURES = [f"f{i}" for i in range(16)]
FAULTS = ["imbalance", "misalignment", "looseness", "bearing_wear"]
WINDOWS_PER_DAY = 1440          # one window per minute
CONFIRMATION_WINDOWS = 2
THRESHOLD_PERCENTILE = 99.5


# ---------------------------------------------------------------- data

def load_splits(seed=SEED):
    """Split by machine so no machine appears in two splits.

    Healthy machines: 70% train, 15% validation, 15% test.
    Faulty machines: half validation (model selection), half test (reporting).
    The autoencoder only ever trains on healthy windows.
    """
    data = pd.read_csv(ROOT / "window_dataset.csv")
    rng = np.random.default_rng(seed)

    healthy_ids = np.array(sorted(data.loc[data.fault == "none", "machine"].unique()))
    rng.shuffle(healthy_ids)
    n_train = int(0.70 * len(healthy_ids))
    n_val = int(0.15 * len(healthy_ids))
    split = {m: "train" for m in healthy_ids[:n_train]}
    split.update({m: "val" for m in healthy_ids[n_train:n_train + n_val]})
    split.update({m: "test" for m in healthy_ids[n_train + n_val:]})
    for fault in FAULTS:
        ids = np.array(sorted(data.loc[data.fault == fault, "machine"].unique()))
        rng.shuffle(ids)
        half = len(ids) // 2
        split.update({m: "val" for m in ids[:half]})
        split.update({m: "test" for m in ids[half:]})
    data["split"] = data.machine.map(split)

    train = data[(data.split == "train") & (data.fault == "none")]
    mean = train[FEATURES].to_numpy(np.float32).mean(axis=0)
    scale = train[FEATURES].to_numpy(np.float32).std(axis=0)
    scale[scale < 1e-6] = 1.0
    data[FEATURES] = ((data[FEATURES].to_numpy(np.float32) - mean) / scale).astype(np.float32)
    return data, mean, scale


def load_soak(mean, scale):
    """Day-long healthy runs (40 machines x 1,440 windows) for false-alarm rates."""
    soak = pd.read_csv(ROOT / "soak_dataset.csv")
    soak[FEATURES] = ((soak[FEATURES].to_numpy(np.float32) - mean) / scale).astype(np.float32)
    return soak


def arrays(frame):
    return frame[FEATURES].to_numpy(np.float32)


# ---------------------------------------------------------------- models

def build_autoencoder(hidden, bottleneck, seed,
                      name="autoencoder"):
    """Builds a 16-hidden-bottleneck-hidden-16 autoencoder.

    Hidden layers use ReLU and the output is linear. The seed
    fixes the initial weights; train_autoencoder reuses it for
    the order in which training windows are shuffled.
    """
    tf.keras.utils.set_random_seed(seed)
    return tf.keras.Sequential([
        tf.keras.layers.Input(shape=(len(FEATURES),)),
        tf.keras.layers.Dense(hidden, activation="relu"),
        tf.keras.layers.Dense(bottleneck, activation="relu"),
        tf.keras.layers.Dense(hidden, activation="relu"),
        tf.keras.layers.Dense(len(FEATURES)),
    ], name=name)


def train_autoencoder(model, x_train, x_val, seed, epochs=300,
                      patience=20, y_train=None, y_val=None,
                      callbacks=(), lr=0.003):
    tf.keras.utils.set_random_seed(seed)
    optimiser = tf.keras.optimizers.Adam(lr)
    model.compile(optimizer=optimiser, loss="mse")
    history = model.fit(
        x_train, x_train if y_train is None else y_train,
        validation_data=(x_val,
                         x_val if y_val is None else y_val),
        epochs=epochs, batch_size=256, verbose=0, shuffle=True,
        callbacks=[tf.keras.callbacks.EarlyStopping(
            patience=patience, restore_best_weights=True),
            *callbacks],
    )
    return history


def reconstruction_error(x, x_hat):
    return np.mean((x - x_hat) ** 2, axis=1)


def keras_scores(model, x):
    return reconstruction_error(x, model.predict(x, verbose=0, batch_size=2048))


# ---------------------------------------------------------------- TFLite

def to_tflite(model, mode, x_train=None):
    """mode: 'float32', 'dynamic_range', or 'int8'."""
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    if mode in ("dynamic_range", "int8"):
        converter.optimizations = [tf.lite.Optimize.DEFAULT]
    if mode == "int8":
        rng = np.random.default_rng(SEED)
        count = min(1000, len(x_train))
        sample = x_train[rng.choice(len(x_train), size=count,
                                    replace=False)]

        def representative():
            for row in sample:
                yield [row.reshape(1, -1)]

        converter.representative_dataset = representative
        int8_ops = tf.lite.OpsSet.TFLITE_BUILTINS_INT8
        converter.target_spec.supported_ops = [int8_ops]
        converter.inference_input_type = tf.int8
        converter.inference_output_type = tf.int8
    if mode in ("dynamic_range", "int8"):
        # Recent converters give every output neuron of a
        # dense layer its own weight scale (per-channel). The
        # TensorFlow Lite Micro release used by the firmware
        # applies one scale per fully connected layer, so
        # request per-tensor weights to keep device and host
        # results identical.
        setattr(converter, "_experimental_disable_per_channel_"
                "quantization_for_dense_layers", True)
    return converter.convert()


def tflite_predict(tflite_model, x):
    """Runs a TFLite model the way the firmware does and returns float outputs."""
    interpreter = tf.lite.Interpreter(model_content=tflite_model)
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]
    interpreter.resize_tensor_input(inp["index"], [len(x), x.shape[1]])
    interpreter.allocate_tensors()
    if inp["dtype"] == np.int8:
        scale, zero = inp["quantization"]
        q = np.clip(np.round(x / scale + zero), -128, 127).astype(np.int8)
        interpreter.set_tensor(inp["index"], q)
    else:
        interpreter.set_tensor(inp["index"], x.astype(np.float32))
    interpreter.invoke()
    raw = interpreter.get_tensor(out["index"])
    if out["dtype"] == np.int8:
        scale, zero = out["quantization"]
        return (raw.astype(np.float32) - zero) * scale
    return raw.astype(np.float32)


def tflite_scores(tflite_model, x):
    return reconstruction_error(x, tflite_predict(tflite_model, x))


def gzip_size(blob):
    return len(gzip.compress(blob, compresslevel=9))


# ---------------------------------------------------------------- metrics

def threshold_from(healthy_val_scores, percentile=THRESHOLD_PERCENTILE):
    return float(np.percentile(healthy_val_scores, percentile))


def false_alarms_per_day(frame, scores, threshold):
    """Confirmed false alarms per day on healthy machines.

    An alarm is raised when CONFIRMATION_WINDOWS consecutive
    windows from one machine exceed the threshold; a new alarm
    needs the state to clear first. Rates assume one window per
    minute.
    """
    alarms = 0
    windows = 0
    healthy = frame.fault.to_numpy() == "none"
    machines = frame.machine.to_numpy()
    above = scores > threshold
    for machine in np.unique(machines[healthy]):
        flags = above[(machines == machine) & healthy]
        run = 0
        for flag in flags:
            run = run + 1 if flag else 0
            if run == CONFIRMATION_WINDOWS:
                alarms += 1
        windows += len(flags)
    return alarms / windows * WINDOWS_PER_DAY


def evaluate(frame, scores, threshold, soak=None, soak_scores=None):
    """Window-level metrics plus per-fault and per-severity recall.

    False alarms per day are measured on the day-long healthy soak runs when
    they are supplied, and on the healthy test machines otherwise.
    """
    is_fault = frame.fault.to_numpy() != "none"
    flagged = scores > threshold
    tp = int(np.sum(flagged & is_fault))
    fp = int(np.sum(flagged & ~is_fault))
    fn = int(np.sum(~flagged & is_fault))
    precision = tp / max(tp + fp, 1)
    recall = tp / max(tp + fn, 1)
    f1 = 2 * precision * recall / max(precision + recall, 1e-12)
    result = {
        "threshold": float(threshold),
        "auc": float(roc_auc_score(is_fault, scores)),
        "precision": precision,
        "recall": recall,
        "f1": f1,
        "false_positive_rate": fp / max(int(np.sum(~is_fault)), 1),
        "false_alarms_per_day": (false_alarms_per_day(soak, soak_scores, threshold)
                                 if soak is not None else
                                 false_alarms_per_day(frame, scores, threshold)),
        "recall_by_fault": {},
        "recall_by_severity": {},
    }
    if soak is not None:
        result["unconfirmed_alarms_per_day"] = float(np.mean(soak_scores > threshold)) * WINDOWS_PER_DAY
    faults = frame.fault.to_numpy()
    severity = frame.severity.to_numpy()
    for fault in FAULTS:
        mask = faults == fault
        result["recall_by_fault"][fault] = float(flagged[mask].mean())
    for name, low, high in (("mild", 0.0, 0.3), ("moderate", 0.3, 0.6), ("severe", 0.6, 1.01)):
        mask = is_fault & (severity >= low) & (severity < high)
        result["recall_by_severity"][name] = float(flagged[mask].mean())
    return result


def save_json(name, payload):
    (RESULTS / name).write_text(json.dumps(payload, indent=2))
    print("Saved", RESULTS / name)
