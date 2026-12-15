"""Experiment 2: the operators, size, and interface of every model
deployed in this book. The firmware's operator resolver must register
every operator a model uses."""

from pathlib import Path

import numpy as np
import tensorflow as tf

from common import BOOK, save_json

MODELS = {
    "Chapter 5 greenhouse autoencoder":
        "Chapter05/model/greenhouse_autoencoder_int8.tflite",
    "Chapter 6 pump autoencoder":
        "Chapter06/model/deployed_autoencoder_int8.tflite",
    "Chapter 6 large pump autoencoder":
        "Chapter06/model/large_autoencoder_int8.tflite",
    "Chapter 7 cold-room classifier":
        "Chapter07/model/fault_classifier_int8.tflite",
    "Chapter 8 behaviour autoencoder":
        "Chapter08/model/behavior_model_int8.tflite",
}
NO_DELEGATE = (tf.lite.experimental.OpResolverType
               .BUILTIN_WITHOUT_DEFAULT_DELEGATES)


def main():
    inventory = {}
    for name, rel in MODELS.items():
        path = BOOK / rel
        it = tf.lite.Interpreter(model_path=str(path),
                                 experimental_op_resolver_type=NO_DELEGATE)
        it.allocate_tensors()
        ops = [o["op_name"] for o in it._get_ops_details()]
        inp = it.get_input_details()[0]
        out = it.get_output_details()[0]
        inventory[name] = {
            "file": rel,
            "bytes": Path(path).stat().st_size,
            "operators": {op: ops.count(op) for op in sorted(set(ops))},
            "input": [int(v) for v in inp["shape"]],
            "output": [int(v) for v in out["shape"]],
            "types": f"{np.dtype(inp['dtype'])} in, "
                     f"{np.dtype(out['dtype'])} out",
        }
        print(name, inventory[name])
    save_json("operator_inventory.json", inventory)


if __name__ == "__main__":
    main()
