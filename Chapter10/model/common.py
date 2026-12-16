"""Shared paths and helpers for the Chapter 10 experiments.

Chapter 10 evaluates the Chapter 5 greenhouse detectors beyond accuracy:
window-level metrics, latency, energy, and the effect of the sampling
period. The Chapter 5 helpers are loaded under the name ch5.
"""

import importlib.util
import json
import sys
from pathlib import Path

ROOT = Path(__file__).parent
RESULTS = ROOT / "results"
FIGURES = ROOT / "figures"
BOOK = ROOT.parent.parent
CH5 = BOOK / "Chapter05" / "model"


def _load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


# Chapter 5's classic_detectors.py imports "common", so the Chapter 5
# folder is searched first while it loads.
sys.path.insert(0, str(CH5))
ch5 = _load("ch5_common", CH5 / "common.py")
sys.modules["common_ch5"] = ch5
_saved = sys.modules.get("common")
sys.modules["common"] = ch5
classic = _load("ch5_classic", CH5 / "classic_detectors.py")
if _saved is not None:
    sys.modules["common"] = _saved
else:
    del sys.modules["common"]
sys.path.remove(str(CH5))


def save_json(name, payload):
    (RESULTS / name).write_text(json.dumps(payload, indent=2))
