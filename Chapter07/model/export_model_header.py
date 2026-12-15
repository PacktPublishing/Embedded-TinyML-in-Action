"""Write firmware/fault_model_data.h from the INT8 model and its metadata."""

from pathlib import Path
import json

ROOT = Path(__file__).parent
FIRMWARE = ROOT.parent / "firmware"

model_bytes = (ROOT / "fault_classifier_int8.tflite").read_bytes()
metadata = json.loads((ROOT / "training_metadata.json").read_text())


def float_array(values):
    return ", ".join(f"{v:.9g}f" for v in values)


byte_lines = [
    "    " + ", ".join(f"0x{b:02x}" for b in model_bytes[i:i + 12])
    for i in range(0, len(model_bytes), 12)
]

byte_blob = ",\n".join(byte_lines)

header = f"""#pragma once

#include <stddef.h>
#include <stdint.h>

// Generated from model/fault_classifier_int8.tflite.
// Do not edit manually.

namespace FaultModel {{

constexpr size_t FEATURE_COUNT = {len(metadata["features"])};
constexpr size_t CLASS_COUNT = {len(metadata["classes"])};

constexpr float FEATURE_MEAN[FEATURE_COUNT] = {{
    {float_array(metadata["scaler_mean"])}
}};

constexpr float FEATURE_SCALE[FEATURE_COUNT] = {{
    {float_array(metadata["scaler_scale"])}
}};

constexpr float INPUT_QUANT_SCALE = {metadata["int8_input_scale"]:.9g}f;
constexpr int32_t INPUT_ZERO_POINT = {metadata["int8_input_zero_point"]};

constexpr float OUTPUT_QUANT_SCALE = {metadata["int8_output_scale"]:.9g}f;
constexpr int32_t OUTPUT_ZERO_POINT = {metadata["int8_output_zero_point"]};

alignas(16) const unsigned char MODEL_DATA[] = {{
{byte_blob}
}};

constexpr size_t MODEL_DATA_LEN = sizeof(MODEL_DATA);

}}  // namespace FaultModel
"""

output = FIRMWARE / "fault_model_data.h"
output.write_text(header)
print("Generated:", output)
print("Model bytes:", len(model_bytes))
