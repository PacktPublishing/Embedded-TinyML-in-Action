"""Experiment 5: how many greenhouse monitors one channel can carry.

LoRaWAN devices transmit without listening first, as in pure ALOHA, so
two uplinks that overlap in time on the same channel and spreading
factor collide. With N devices each sending U uplinks per day of
duration T, the probability that a given uplink survives is
exp(-2 * G), where G = N * U * T / 86400 is the channel load. This is
the standard pure-ALOHA model: it ignores capture effects and the
partial orthogonality of spreading factors, so it is pessimistic for
mixed networks, and it is used here only to compare policies.
"""

import json
import math

from common import RESULTS
from reporting_sim import FRAME
from radio import lorawan_uplink

TARGET = 0.99           # uplinks that must survive collisions


def main():
    rep = json.loads((RESULTS / "reporting.json").read_text())
    out = {"target_success": TARGET}
    load_max = -math.log(TARGET) / 2
    for policy, kind in (("stream", "features"),
                         ("summary", "summary"),
                         ("event_status", "event")):
        for sf in (7, 9, 12):
            r = rep["results"][f"{policy}|sf{sf}|loss0.0"]
            t = lorawan_uplink(FRAME[kind], sf)["time_on_air_s"]
            per_device = r["uplinks_per_day"] * t / 86400
            devices = load_max / per_device
            out[f"{policy}|sf{sf}"] = {
                "uplinks_per_day": r["uplinks_per_day"],
                "time_on_air_s": t,
                "channel_load_per_device": per_device,
                "devices_at_99pct": devices}
            print(policy, sf, round(devices))
    (RESULTS / "network_capacity.json").write_text(
        json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
