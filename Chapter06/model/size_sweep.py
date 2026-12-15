"""Experiment 2: how autoencoder size affects detection and footprint.

Two sweeps, each trained with three seeds:
  * hidden width 4 to 64 with a 6-unit bottleneck
  * bottleneck 2 to 16 with 32 hidden units

The deployed size is the smallest model whose mean validation F1 is within
0.01 of the best. Test results are reported for every configuration.

Run everything in one process:      python size_sweep.py
Or split it across two processes:   python size_sweep.py 0 2 & python size_sweep.py 1 2
                                     python size_sweep.py merge
"""

import json
import sys

import numpy as np

from common import (RESULTS, arrays, build_autoencoder, evaluate, keras_scores,
                    load_soak, load_splits, save_json, threshold_from,
                    to_tflite, train_autoencoder)

SEEDS = [0, 1, 2]
CONFIGS = sorted({(h, 6) for h in (4, 8, 16, 32, 64)} |
                 {(32, b) for b in (2, 4, 6, 8, 12, 16)})

if len(sys.argv) > 1 and sys.argv[1] == "merge":
    MODE, SHARD, SHARDS = "merge", 0, 1
elif len(sys.argv) > 2:
    MODE, SHARD, SHARDS = "shard", int(sys.argv[1]), int(sys.argv[2])
else:
    MODE, SHARD, SHARDS = "all", 0, 1

data, mean, scale = load_splits()
soak = load_soak(mean, scale)
train = data[(data.split == "train") & (data.fault == "none")]
val_healthy = data[(data.split == "val") & (data.fault == "none")]
val = data[data.split == "val"]
test = data[data.split == "test"]

rows = []
for hidden, bottleneck in (CONFIGS[SHARD::SHARDS] if MODE != "merge" else []):
    runs = []
    for seed in SEEDS:
        model = build_autoencoder(hidden, bottleneck, seed)
        history = train_autoencoder(model, arrays(train), arrays(val_healthy), seed)
        threshold = threshold_from(keras_scores(model, arrays(val_healthy)))
        val_result = evaluate(val, keras_scores(model, arrays(val)), threshold)
        test_result = evaluate(test, keras_scores(model, arrays(test)), threshold,
                               soak, keras_scores(model, arrays(soak)))
        int8_bytes = len(to_tflite(model, "int8", arrays(train)))
        runs.append({"seed": seed, "epochs": len(history.history["loss"]),
                     "val": val_result, "test": test_result, "int8_bytes": int8_bytes})
        print(f"{hidden:3d}-{bottleneck:<3d} seed {seed}: val F1 {val_result['f1']:.3f} "
              f"test F1 {test_result['f1']:.3f} AUC {test_result['auc']:.3f} "
              f"FA/day {test_result['false_alarms_per_day']:.2f}", flush=True)

    def mean_of(split, key):
        return float(np.mean([r[split][key] for r in runs]))

    rows.append({
        "hidden": hidden,
        "bottleneck": bottleneck,
        "parameters": int(model.count_params()),
        "float32_weight_bytes": int(model.count_params()) * 4,
        "int8_model_bytes": runs[0]["int8_bytes"],
        "val_f1": mean_of("val", "f1"),
        "test_f1": mean_of("test", "f1"),
        "test_f1_std": float(np.std([r["test"]["f1"] for r in runs])),
        "test_auc": mean_of("test", "auc"),
        "test_recall": mean_of("test", "recall"),
        "test_precision": mean_of("test", "precision"),
        "test_false_alarms_per_day": mean_of("test", "false_alarms_per_day"),
        "test_recall_mild": float(np.mean([r["test"]["recall_by_severity"]["mild"] for r in runs])),
        "test_recall_severe": float(np.mean([r["test"]["recall_by_severity"]["severe"] for r in runs])),
        "runs": runs,
    })

if MODE == "shard":
    (RESULTS / f"size_sweep_part{SHARD}.json").write_text(json.dumps(rows, indent=2))
    sys.exit(0)
if MODE == "merge":
    for part in sorted(RESULTS.glob("size_sweep_part*.json")):
        rows += json.loads(part.read_text())
        part.unlink()
rows.sort(key=lambda r: (r["hidden"], r["bottleneck"]))

best = max(r["val_f1"] for r in rows)
eligible = [r for r in rows if r["val_f1"] >= best - 0.01]
selected = min(eligible, key=lambda r: r["parameters"])
print(f"\nBest validation F1 {best:.3f}; selected {selected['hidden']}-{selected['bottleneck']} "
      f"({selected['parameters']} parameters)")

save_json("size_sweep.json", {
    "seeds": SEEDS,
    "selection_rule": "smallest model with mean validation F1 within 0.01 of the best",
    "best_val_f1": best,
    "selected": {"hidden": selected["hidden"], "bottleneck": selected["bottleneck"]},
    "configs": rows,
})
