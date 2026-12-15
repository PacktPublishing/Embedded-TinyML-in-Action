"""Shared helpers for the Chapter 5 detector comparison.

The dataset comes from tools/detector_lab, which runs the Chapter 4
greenhouse simulator and data pipeline. Each window is labelled by
comparing the greenhouse with a fault-free twin that shares its seed.
"""

from pathlib import Path
import json

import numpy as np
import pandas as pd
import tensorflow as tf

tf.config.threading.set_intra_op_parallelism_threads(1)
tf.config.threading.set_inter_op_parallelism_threads(1)

ROOT = Path(__file__).parent
RESULTS = ROOT / "results"
FIGURES = ROOT / "figures"
RESULTS.mkdir(exist_ok=True)
FIGURES.mkdir(exist_ok=True)

FEATURES = ["t_mean", "t_std", "t_min", "t_max", "t_slope",
            "rh_mean", "rh_std", "rh_min", "rh_max", "rh_slope",
            "held_fraction", "hour_sin", "hour_cos"]
CONDITIONS = ["vent_stuck", "heater_failed", "irrigation_missed",
              "sensor_stuck"]
WINDOWS_PER_DAY = 288           # one window every five minutes
MINUTES_PER_WINDOW = 5
CONFIRMATION_WINDOWS = 2
THRESHOLD_PERCENTILE = 99.5


def load():
    """Returns the dataset and the scaler fitted on normal training data."""
    data = pd.read_csv(ROOT / "window_dataset.csv")
    train = data[data.split == "train"]
    mean = train[FEATURES].to_numpy(np.float32).mean(axis=0)
    scale = train[FEATURES].to_numpy(np.float32).std(axis=0)
    scale[scale < 1e-6] = 1.0
    return data, mean.astype(np.float32), scale.astype(np.float32)


def scaled(frame, mean, scale):
    x = frame[FEATURES].to_numpy(np.float32)
    return ((x - mean) / scale).astype(np.float32)


# ---------------------------------------------------------- decisions

def confirm(alarm, episodes, windows=CONFIRMATION_WINDOWS):
    """An alarm stands only after `windows` consecutive flagged windows
    of the same episode."""
    alarm = np.asarray(alarm, dtype=bool)
    episodes = np.asarray(episodes)
    out = np.zeros_like(alarm)
    run = 0
    for i in range(len(alarm)):
        if i and episodes[i] != episodes[i - 1]:
            run = 0
        run = run + 1 if alarm[i] else 0
        out[i] = run >= windows
    return out


def evaluate(test, raw_alarm):
    """Confirmed detection results on the test split.

    For each fault type: how many episodes with a visible effect were
    detected, and the median delay from the first anomalous window to
    the first confirmed alarm. For normal episodes: confirmed alarm
    events per day (a run of alarm windows counts once).
    """
    alarm = confirm(raw_alarm, test.episode.values)
    frame = test.assign(alarm=alarm)
    result = {}

    normal = frame[frame.condition == "normal"]
    days = len(normal) / WINDOWS_PER_DAY
    starts = normal.alarm & ~normal.groupby("episode").alarm.shift(
        fill_value=False)
    result["false_alarms_per_day"] = float(starts.sum() / days)

    for condition in CONDITIONS:
        detected, total, delays = 0, 0, []
        for _, ep in frame[frame.condition == condition].groupby(
                "episode"):
            labelled = ep[ep.label == 1]
            if labelled.empty:
                continue            # the fault had no visible effect
            total += 1
            onset = labelled["sample"].iloc[0]
            hits = ep[ep.alarm & (ep.label == 1)]
            if hits.empty:
                continue
            detected += 1
            delays.append((hits["sample"].iloc[0] - onset) / 2.0)
        result[condition] = {
            "detected": detected,
            "episodes": total,
            "median_delay_min": (float(np.median(delays))
                                 if delays else None),
        }
    return result


# ------------------------------------------------------------- models

def build_autoencoder(hidden, bottleneck, seed):
    tf.keras.utils.set_random_seed(seed)
    return tf.keras.Sequential([
        tf.keras.layers.Input(shape=(len(FEATURES),)),
        tf.keras.layers.Dense(hidden, activation="relu"),
        tf.keras.layers.Dense(bottleneck, activation="relu"),
        tf.keras.layers.Dense(hidden, activation="relu"),
        tf.keras.layers.Dense(len(FEATURES)),
    ], name=f"autoencoder_{hidden}_{bottleneck}")


def train_autoencoder(model, x_train, x_val, seed, epochs=1000,
                      patience=25, lr=0.003):
    tf.keras.utils.set_random_seed(seed)
    model.compile(optimizer=tf.keras.optimizers.Adam(lr), loss="mse")
    return model.fit(
        x_train, x_train, validation_data=(x_val, x_val),
        epochs=epochs, batch_size=256, verbose=0, shuffle=True,
        callbacks=[tf.keras.callbacks.EarlyStopping(
            patience=patience, restore_best_weights=True)])


def reconstruction_error(x, x_hat):
    return np.mean((x - x_hat) ** 2, axis=1)


def keras_scores(model, x):
    return reconstruction_error(
        x, model.predict(x, verbose=0, batch_size=4096))


def to_tflite_int8(model, x_train, seed=42):
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    converter.optimizations = [tf.lite.Optimize.DEFAULT]
    rng = np.random.default_rng(seed)
    sample = x_train[rng.choice(len(x_train), 1000,
                                replace=False)]

    def representative():
        for row in sample:
            yield [row.reshape(1, -1)]

    converter.representative_dataset = representative
    converter.target_spec.supported_ops = [
        tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
    converter.inference_input_type = tf.int8
    converter.inference_output_type = tf.int8
    # The TensorFlow Lite Micro release used by the firmware
    # applies one weight scale per fully connected layer (see
    # Chapter 6).
    setattr(converter, "_experimental_disable_per_channel_"
            "quantization_for_dense_layers", True)
    return converter.convert()


def to_tflite_float(model):
    return tf.lite.TFLiteConverter.from_keras_model(model).convert()


def tflite_predict(blob, x):
    interpreter = tf.lite.Interpreter(model_content=blob)
    inp = interpreter.get_input_details()[0]
    out = interpreter.get_output_details()[0]
    interpreter.resize_tensor_input(inp["index"], [len(x), x.shape[1]])
    interpreter.allocate_tensors()
    if inp["dtype"] == np.int8:
        s, z = inp["quantization"]
        q = np.clip(np.round(x / s + z), -128, 127).astype(np.int8)
        interpreter.set_tensor(inp["index"], q)
    else:
        interpreter.set_tensor(inp["index"], x)
    interpreter.invoke()
    raw = interpreter.get_tensor(out["index"])
    if out["dtype"] == np.int8:
        s, z = out["quantization"]
        return (raw.astype(np.float32) - z) * s
    return raw


def tflite_scores(blob, x):
    return reconstruction_error(x, tflite_predict(blob, x))


def threshold_from(scores, percentile=THRESHOLD_PERCENTILE):
    return float(np.percentile(scores, percentile))


def save_json(name, payload):
    with open(RESULTS / name, "w") as f:
        json.dump(payload, f, indent=2)
