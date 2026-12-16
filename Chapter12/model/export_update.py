"""Builds the model packages the server sends in Chapter 12.

The update is the model drift_year.py trained at deployment week 12
(early July) from the reference unit's last four weeks, with its
scaler, threshold and range, read from updates/week12.*. The package is a 224-byte manifest
followed by the INT8 model (see firmware/model_package.h). The
manifest also carries one known window and the score the server
computed for it, so the device can check the model it received.

Writes:
  firmware/update_package.h  the good update (version 2) and the
                             settings the server would send instead
  tools/test_packages.h      three faulty packages for the host
                             fault campaign: wrong scaler, settings
                             outside the safety envelope, and a
                             float model the firmware cannot run
  results/update_package.json
"""

import json
import struct
import zlib

import numpy as np
import pandas as pd

import drift_year as dy
from common import ROOT, RESULTS, ch5, save_json

UPDATE_ORDER = 12
FIRMWARE = ROOT.parent / "firmware"
TOOLS = ROOT.parent / "tools"
MANIFEST_BYTES = 224


def manifest(version, blob, settings, quant, mean, scale, parity_x,
             parity_score, tolerance):
    s = settings
    body = struct.pack(
        "<IHHI5f fi fi", 0x314D4847, version, len(blob),
        zlib.crc32(blob) & 0xFFFFFFFF,
        s["threshold"], s["range"]["t_mean"][0],
        s["range"]["t_mean"][1], s["range"]["rh_mean"][0],
        s["range"]["rh_mean"][1],
        quant[0], quant[1], quant[2], quant[3])
    body += struct.pack("<13f", *mean)
    body += struct.pack("<13f", *scale)
    body += struct.pack("<13f", *parity_x)
    body += struct.pack("<ff", parity_score, tolerance)
    body += struct.pack("<II", 0, 0)
    body += struct.pack("<I", zlib.crc32(body) & 0xFFFFFFFF)
    assert len(body) == MANIFEST_BYTES, len(body)
    return body


def quantisation(blob):
    import tensorflow as tf
    it = tf.lite.Interpreter(model_content=blob)
    i = it.get_input_details()[0]["quantization"]
    o = it.get_output_details()[0]["quantization"]
    return float(i[0]), int(i[1]), float(o[0]), int(o[1])


def c_array(name, data):
    rows = [", ".join(f"0x{b:02X}" for b in data[k:k + 12])
            for k in range(0, len(data), 12)]
    body = ",\n    ".join(rows)
    return (f"alignas(16) const uint8_t {name}[] = {{\n    {body}}};\n"
            f"constexpr size_t {name}_LENGTH = {len(data)};\n")


def main():
    data = pd.read_csv(ROOT / "season_dataset.csv")
    data["order"] = (data.week - dy.DEPLOY_WEEK) % 52
    history = data[(data.order >= UPDATE_ORDER - dy.HISTORY_WEEKS) &
                   (data.order < UPDATE_ORDER)]
    ref = history[history.split == "reference"]
    saved = json.loads((dy.UPDATES / f"week{UPDATE_ORDER:02d}.json")
                       .read_text())
    blob = (dy.UPDATES / f"week{UPDATE_ORDER:02d}.tflite").read_bytes()
    mean = saved["mean"]
    scale = saved["scale"]
    settings = {"threshold": saved["threshold"],
                "range": saved["range"]}

    # The known window: the reference unit's median-scoring window
    # of the latest week.
    latest = ref[ref.order == ref.order.max()]
    x = ((latest[dy.FEATURES].to_numpy(np.float32) -
          np.array(mean, np.float32)) / np.array(scale, np.float32))
    scores = ch5.tflite_scores(blob, x.astype(np.float32))
    k = int(np.argsort(scores)[len(scores) // 2])
    parity_x = [float(v) for v in
                latest[dy.FEATURES].to_numpy(np.float32)[k]]
    parity_score = float(scores[k])
    tolerance = 0.1 * parity_score + 0.001

    quant = quantisation(blob)
    good = manifest(2, blob, settings, quant, mean, scale, parity_x,
                    parity_score, tolerance) + blob

    # Faulty packages, each consistent in its own checksums.
    wrong_mean = list(mean)
    wrong_mean[0] += 5.0
    wrong_mean[2] += 5.0
    wrong_mean[3] += 5.0
    wrong_scaler = manifest(3, blob, settings, quant, wrong_mean,
                            scale, parity_x, parity_score,
                            tolerance) + blob
    wide = json.loads(json.dumps(settings))
    wide["range"]["t_mean"][1] = 40.0
    outside = manifest(4, blob, wide, quant, mean, scale, parity_x,
                       parity_score, tolerance) + blob
    float_blob = (ROOT.parent.parent / "Chapter05" / "model" /
                  "greenhouse_autoencoder_float32.tflite").read_bytes()
    float_pkg = manifest(5, float_blob, settings, quant, mean, scale,
                         parity_x, parity_score, tolerance) + float_blob

    # The settings the server strategy sends at the same week.
    log = json.loads((RESULTS / "drift_year.json").read_text())
    server = log["settings"]["server"][UPDATE_ORDER]

    def setting_line(s):
        r = s["range"]
        return (f"{{{s['threshold']:.6f}f, {r['t_mean'][0]:.2f}f, "
                f"{r['t_mean'][1]:.2f}f, {r['rh_mean'][0]:.2f}f, "
                f"{r['rh_mean'][1]:.2f}f}}")

    header = (
        "#pragma once\n\n"
        "#include <stddef.h>\n#include <stdint.h>\n\n"
        "#include \"detection_settings.h\"\n\n"
        "// Generated by model/export_update.py: the model the "
        "server\n// trains in early July, as a package (manifest "
        "and model),\n// and the settings it would send "
        "instead.\nnamespace UpdatePackage {\n\n"
        "constexpr uint16_t VERSION = 2;\n"
        + c_array("DATA", good).replace("DATA_LENGTH", "LENGTH") +
        f"\nconstexpr DetectionSettings SERVER_SETTINGS = "
        f"{setting_line(server)};\n\n}}  // namespace UpdatePackage\n")
    (FIRMWARE / "update_package.h").write_text(header)

    tests = (
        "#pragma once\n\n#include <stddef.h>\n#include <stdint.h>\n\n"
        "// Generated by model/export_update.py: packages that "
        "must be\n// refused. Each has valid checksums.\n"
        "namespace TestPackages {\n\n"
        "// Version 3: feature means shifted by 5 C.\n"
        + c_array("WRONG_SCALER", wrong_scaler) +
        "\n// Version 4: upper temperature limit 40 C.\n"
        + c_array("OUTSIDE_ENVELOPE", outside) +
        "\n// Version 5: the float32 model.\n"
        + c_array("FLOAT_MODEL", float_pkg) +
        "\n}  // namespace TestPackages\n")
    (TOOLS / "test_packages.h").write_text(tests)

    save_json("update_package.json", {
        "version": 2,
        "deployment_week": UPDATE_ORDER,
        "model_bytes": len(blob),
        "package_bytes": len(good),
        "fragments": -(-len(good) // 100),
        "settings": settings,
        "server_settings": server,
        "parity_score": parity_score,
        "parity_tolerance": tolerance,
        "quantisation": quant,
    })
    print(f"package {len(good)} B ({len(blob)} B model), "
          f"{-(-len(good) // 100)} fragments; parity "
          f"{parity_score:.4f}")


if __name__ == "__main__":
    main()
