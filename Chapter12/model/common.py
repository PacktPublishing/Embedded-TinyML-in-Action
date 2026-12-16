"""Shared paths and helpers for the Chapter 12 experiments.

Chapter 12 follows the Chapter 5 greenhouse monitor through a year of
seasons. The Chapter 5 helpers are loaded under the name ch5, and the
Chapter 11 radio model under the name radio.
"""

import importlib.util
import json
import sys
from pathlib import Path

ROOT = Path(__file__).parent
RESULTS = ROOT / "results"
FIGURES = ROOT / "figures"
RESULTS.mkdir(exist_ok=True)
FIGURES.mkdir(exist_ok=True)
BOOK = ROOT.parent.parent
CH5 = BOOK / "Chapter05" / "model"
CH11 = BOOK / "Chapter11" / "model"


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


ch5 = _load("ch5_common", CH5 / "common.py")
radio = _load("ch11_radio", CH11 / "radio.py")


def deployed():
    """The Chapter 5 INT8 model, its scaler, threshold and range."""
    info = json.loads((CH5 / "results" / "autoencoder.json").read_text())
    blob = (CH5 / "greenhouse_autoencoder_int8.tflite").read_bytes()
    return {
        "blob": blob,
        "mean": info["scaler_mean"],
        "scale": info["scaler_scale"],
        "threshold": info["int8"]["threshold"],
        "range": info["range_limits"],
    }


def save_json(name, payload):
    (RESULTS / name).write_text(json.dumps(payload, indent=2))
