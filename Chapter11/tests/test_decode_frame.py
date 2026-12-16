"""Checks tools/decode_frame.py against a frame built by the
firmware's codec (tests/reporting_test.cpp encodes the same values).

    python tests/test_decode_frame.py
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent.parent / "tools"))
from decode_frame import decode  # noqa: E402

# Alarm raised by the autoencoder: sequence 7, minute 835,
# 25.2 C, 63.4 %RH (sent as 63.5), score 2.04 x threshold (2.03).
FRAME = bytes([0x16, 0x07, 0x03, 0x43, 0x09, 0xD8, 0x7F, 0x41])

d = decode(FRAME)
ok = (d["type"] == "alarm raised" and
      d["flags"] == ["autoencoder", "alarm active"] and
      d["sequence"] == 7 and d["minutes"] == 835 and
      abs(d["t_mean_c"] - 25.2) < 1e-9 and d["rh_mean_pct"] == 63.5 and
      abs(d["score_ratio"] - 65 / 32) < 1e-9)
print(d)
print("PASS" if ok else "FAIL")
sys.exit(0 if ok else 1)
