"""Shared paths and helpers for the Chapter 9 deployment experiments.

Chapter 9 deploys models trained earlier in the book: the greenhouse
autoencoder from Chapter 5 (the running example), the cold-room
classifier from Chapter 7, and the device behaviour autoencoder from
Chapter 8.
"""

import importlib.util
import json
import subprocess
from pathlib import Path

import numpy as np

ROOT = Path(__file__).parent
BOOK = ROOT.parent.parent
RESULTS = ROOT / "results"
RESULTS.mkdir(exist_ok=True)
MODELS = ROOT / "models"
MODELS.mkdir(exist_ok=True)

# The Chapter 5 helpers: dataset, scaler, evaluation, conversion.
_spec = importlib.util.spec_from_file_location(
    "ch5_common", BOOK / "Chapter05" / "model" / "common.py")
ch5 = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(ch5)

# Desktop build of TensorFlow Lite Micro with the ESP32 kernels.
TFLM_SCORES = ROOT.parent / "tools" / "tflm_scores"


def device_scores(blob, x, features):
    """Scores rows with the TensorFlow Lite Micro kernels the ESP32
    uses. Returns (status, scores or None, arena bytes)."""
    model = RESULTS / "_model.tflite"
    rows = RESULTS / "_rows.f32"
    out = RESULTS / "_scores.txt"
    model.write_bytes(blob)
    np.asarray(x, dtype=np.float32).tofile(rows)
    run = subprocess.run([str(TFLM_SCORES), str(model), str(rows),
                          str(features), str(out)],
                         capture_output=True, text=True)
    status = run.stdout.strip().splitlines()[-1] if run.stdout else ""
    for p in (model, rows):
        p.unlink()
    if not status.startswith("OK"):
        return status, None, None
    scores = np.loadtxt(out, ndmin=1)
    out.unlink()
    return "OK", scores, int(status.split()[-1])


def save_json(name, payload):
    (RESULTS / name).write_text(json.dumps(payload, indent=2))
