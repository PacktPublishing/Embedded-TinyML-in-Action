"""Decodes the Chapter 11 frames on the receiving side.

    python tools/decode_frame.py "16 00 00 73 09 9C 7D 38"

The layout matches firmware/report_codec.cpp: the first byte holds
the frame type in its high nibble and the detector flags in its low
nibble, and every value is a scaled integer.
"""

import sys

TYPES = {1: "alarm raised", 2: "alarm cleared", 3: "status",
         4: "summary", 5: "features"}
FLAGS = {1: "range", 2: "autoencoder", 4: "alarm active"}


def i16(b, i):
    v = (b[i] << 8) | b[i + 1]
    return v - 65536 if v >= 32768 else v


def decode(frame: bytes) -> dict:
    kind = frame[0] >> 4
    out = {"type": TYPES.get(kind, f"unknown {kind}"),
           "flags": [n for bit, n in FLAGS.items()
                     if frame[0] & bit],
           "sequence": frame[1]}
    if kind in (1, 2, 3) and len(frame) == 8:
        out.update(minutes=i16(frame, 2) & 0xFFFF,
                   t_mean_c=i16(frame, 4) / 100,
                   rh_mean_pct=frame[6] / 2,
                   score_ratio=frame[7] / 32)
    elif kind == 4 and len(frame) == 12:
        out.update(minutes=i16(frame, 2) & 0xFFFF,
                   t_min_c=i16(frame, 4) / 100,
                   t_mean_c=i16(frame, 6) / 100,
                   t_max_c=i16(frame, 8) / 100,
                   rh_mean_pct=frame[10] / 2,
                   max_score_ratio=frame[11] / 32)
    elif kind == 5 and len(frame) == 28:
        out["features"] = [i16(frame, 2 + 2 * k) / 1000
                           for k in range(13)]
    return out


if __name__ == "__main__":
    print(decode(bytes.fromhex(" ".join(sys.argv[1:]))))
