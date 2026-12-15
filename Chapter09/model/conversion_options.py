"""Experiment 1: converting the greenhouse autoencoder four ways.

For each option: model size, detection results in Python, and whether
the ESP32's TensorFlow Lite Micro kernels reproduce the Python results.
"""

import numpy as np
import tensorflow as tf

from common import ch5, device_scores, save_json, MODELS



def convert(model, mode, x_train):
    if mode == "int8_per_tensor":
        return ch5.to_tflite_int8(model, x_train)
    converter = tf.lite.TFLiteConverter.from_keras_model(model)
    if mode == "dynamic_range":
        converter.optimizations = [tf.lite.Optimize.DEFAULT]
    if mode == "int8_per_channel":
        converter.optimizations = [tf.lite.Optimize.DEFAULT]
        rng = np.random.default_rng(42)
        sample = x_train[rng.choice(len(x_train), 1000,
                                    replace=False)]
        converter.representative_dataset = lambda: (
            [r.reshape(1, -1)] for r in sample)
        converter.target_spec.supported_ops = [
            tf.lite.OpsSet.TFLITE_BUILTINS_INT8]
        converter.inference_input_type = tf.int8
        converter.inference_output_type = tf.int8
    return converter.convert()


def main():
    data, mean, scale = ch5.load()
    frames = {s: data[data.split == s]
              for s in ("train", "validation", "test")}
    x = {s: ch5.scaled(f, mean, scale) for s, f in frames.items()}
    test = frames["test"]
    model = tf.keras.models.load_model(
        ch5.ROOT / "greenhouse_autoencoder.keras")

    reference = ch5.keras_scores(model, x["test"])
    ref_thr = ch5.threshold_from(ch5.keras_scores(model,
                                                  x["validation"]))
    ref_alarm = ch5.confirm(reference > ref_thr, test.episode.values)

    results = {}
    for mode in ("float32", "dynamic_range", "int8_per_channel",
                 "int8_per_tensor"):
        blob = convert(model, mode, x["train"])
        (MODELS / f"greenhouse_{mode}.tflite").write_bytes(blob)
        py_val = ch5.tflite_scores(blob, x["validation"])
        py_test = ch5.tflite_scores(blob, x["test"])
        thr = ch5.threshold_from(py_val)
        py_alarm = ch5.confirm(py_test > thr, test.episode.values)
        entry = {
            "bytes": len(blob),
            "python_threshold": thr,
            "python_results": ch5.evaluate(test, py_test > thr),
            "python_agreement_with_float_model": float(
                np.mean(py_alarm == ref_alarm)),
        }
        status, dev, arena = device_scores(blob, x["test"], 13)
        entry["device_status"] = status
        if dev is not None:
            dev_alarm = ch5.confirm(dev > thr, test.episode.values)
            gap = np.abs(dev - py_test)
            entry.update({
                "device_arena_bytes_host": arena,
                "device_identical_scores": float(np.mean(gap < 1e-6)),
                "device_largest_score_gap": float(gap.max()),
                "device_raw_decision_mismatches": int(np.sum(
                    (dev > thr) != (py_test > thr))),
                "device_confirmed_agreement": float(
                    np.mean(dev_alarm == py_alarm)),
                "device_results": ch5.evaluate(test, dev > thr),
            })
        results[mode] = entry
        print(mode, len(blob), status,
              entry.get("device_raw_decision_mismatches"),
              entry.get("device_largest_score_gap"), flush=True)
    results["test_windows"] = int(len(test))
    save_json("conversion_options.json", results)


if __name__ == "__main__":
    main()
