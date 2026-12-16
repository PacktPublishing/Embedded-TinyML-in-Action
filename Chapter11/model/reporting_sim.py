"""Experiment 1: four reporting policies for the greenhouse monitor.

The device's confirmed alarms are those of the Chapter 5 monitor (range
threshold or INT8 autoencoder, two windows in a row) on the 200 test
episodes. Each policy decides which frames to send over LoRaWAN; every
frame is delayed by the EU868 1% duty cycle, and lost with probability
p. Alarm frames are confirmed and retried; the others are not.

For each policy, spreading factor, and loss rate, the script reports
uplinks, bytes, and airtime per day of normal operation, the time from
a fault's first anomalous window to the server learning of the alarm,
and how many detected faults the server never hears about.
"""

import json

import numpy as np

from common import RESULTS, ch5, classic
from radio import ASSUMPTIONS, MAX_PAYLOAD, lorawan_uplink

WINDOW_S = 300.0
SUMMARY_S = 1800.0
HEARTBEAT_S = 6 * 3600.0
MAX_ATTEMPTS = 4
FIRST_BACKOFF_S = 60.0
SEEDS = 10

# Application payload of each frame type, in bytes (see
# firmware/report_codec.h).
FRAME = {"event": 8, "status": 8, "summary": 12, "features": 28}

POLICIES = {
    "stream": "Every window's 13 features",
    "summary": "A summary every 30 minutes",
    "event": "Alarm changes, and a heartbeat every 6 hours",
    "event_status": "Alarm changes, a status every 30 minutes "
                    "during an alarm, and a heartbeat every 6 hours",
}


def alarms():
    data, mean, scale = ch5.load()
    train = data[data.split == "train"]
    test = data[data.split == "test"]
    x = {s: ch5.scaled(data[data.split == s], mean, scale)
         for s in ("validation", "test")}
    blob = (ch5.ROOT / "greenhouse_autoencoder_int8.tflite"
            ).read_bytes()
    thr = ch5.threshold_from(ch5.tflite_scores(blob, x["validation"]))
    raw = (ch5.tflite_scores(blob, x["test"]) > thr) | \
        classic.range_alarm(test, classic.range_limits(train))
    test = test.assign(alarm=ch5.confirm(raw, test.episode.values))
    return test


def frames_for(policy, times, alarm):
    """(time, kind, confirmed, carries_alarm) for one episode."""
    out = []
    prev = False
    next_summary = SUMMARY_S
    next_heartbeat = HEARTBEAT_S
    next_status = None
    seen_alarm = False
    for t, a in zip(times, alarm):
        if policy == "stream":
            out.append((t, "features", False, a))
        elif policy == "summary":
            seen_alarm |= a
            if t >= next_summary:
                out.append((t, "summary", False, seen_alarm))
                next_summary += SUMMARY_S
                seen_alarm = False
        else:
            if a != prev:
                out.append((t, "event", True, a))
                next_status = t + SUMMARY_S if a else None
            elif (policy == "event_status" and a and
                  next_status is not None and t >= next_status):
                out.append((t, "status", False, True))
                next_status += SUMMARY_S
            if t >= next_heartbeat:
                out.append((t, "status", False, a))
                next_heartbeat += HEARTBEAT_S
        prev = a
    return out


def transmit(frames, sf, loss, rng):
    """Sends frames in order under the duty cycle. Returns the
    delivery time of each frame (None if lost), and the airtime,
    charge, and number of transmissions used."""
    ready = 0.0
    airtime = charge = 0.0
    sent = 0
    delivered = []
    for t, kind, confirmed, _ in frames:
        info = lorawan_uplink(FRAME[kind], sf, confirmed)
        attempts = MAX_ATTEMPTS if confirmed else 1
        when, got = max(t, ready), None
        for k in range(attempts):
            airtime += info["time_on_air_s"]
            charge += info["charge_mAs"]
            sent += 1
            end = when + info["time_on_air_s"]
            ready = end + info["off_time_s"]
            if rng.random() >= loss:
                got = end
                break
            # No acknowledgement: retry after a growing wait,
            # once the duty cycle allows (as uplink_queue.cpp).
            when = max(when + FIRST_BACKOFF_S * 2 ** k, ready)
        delivered.append(got)
    return delivered, airtime, charge, sent


def run(test, policy, sf, loss, seed):
    rng = np.random.default_rng(seed)
    normal_days = 0.0
    totals = {"uplinks": 0, "bytes": 0, "airtime_s": 0.0,
              "charge_mAs": 0.0}
    latency, unheard, detected = [], 0, 0
    for ep, frame in test.groupby("episode", sort=False):
        times = frame["sample"].values * 30.0
        alarm = frame.alarm.values
        frames = frames_for(policy, times, alarm)
        got, air, chg, sent = transmit(frames, sf, loss, rng)
        cond = frame.condition.iloc[0]
        if cond == "normal":
            normal_days += (times[-1] - times[0]) / 86400.0
            totals["uplinks"] += sent
            totals["bytes"] += sum(FRAME[k] for _, k, _, _ in frames)
            totals["airtime_s"] += air
            totals["charge_mAs"] += chg
            continue
        labelled = frame[frame.label == 1]
        if labelled.empty:
            continue
        onset = labelled["sample"].iloc[0] * 30.0
        hits = frame[(frame.alarm) & (frame.label == 1)]
        if hits.empty:
            continue
        detected += 1
        confirmed_at = hits["sample"].iloc[0] * 30.0
        # The alarm run that covers the first detection may have
        # started earlier; any frame reporting it counts.
        i = int(np.searchsorted(times, confirmed_at))
        while i > 0 and alarm[i - 1]:
            i -= 1
        run_start = times[i]
        heard = [g for (t, _, _, carries), g in zip(frames, got)
                 if carries and g is not None and t >= run_start]
        if heard:
            known = max(min(heard), confirmed_at)
            latency.append((known - onset) / 60.0)
        else:
            unheard += 1
    per_day = {k: v / normal_days for k, v in totals.items()}
    return {**per_day, "detected": detected, "unheard": unheard,
            "latency_min": latency}


def main():
    test = alarms()
    out = {"policies": POLICIES, "frame_bytes": FRAME,
           "max_attempts": MAX_ATTEMPTS, "seeds": SEEDS,
           "max_payload": MAX_PAYLOAD,
           "frame_airtime_s": {
               f"{k}|sf{sf}": lorawan_uplink(b, sf)["time_on_air_s"]
               for k, b in FRAME.items() for sf in (7, 9, 12)},
           "results": {}}
    for policy in POLICIES:
        for sf in (7, 9, 12):
            for loss in (0.0, 0.1, 0.3):
                runs = [run(test, policy, sf, loss, s)
                        for s in range(SEEDS if loss else 1)]
                lat = np.concatenate([r["latency_min"] for r in runs])
                key = f"{policy}|sf{sf}|loss{loss}"
                out["results"][key] = {
                    "uplinks_per_day": float(np.mean(
                        [r["uplinks"] for r in runs])),
                    "bytes_per_day": float(np.mean(
                        [r["bytes"] for r in runs])),
                    "airtime_s_per_day": float(np.mean(
                        [r["airtime_s"] for r in runs])),
                    "charge_mAs_per_day": float(np.mean(
                        [r["charge_mAs"] for r in runs])),
                    "detected": runs[0]["detected"],
                    "unheard_mean": float(np.mean(
                        [r["unheard"] for r in runs])),
                    "latency_median_min": float(np.median(lat)),
                    "latency_p95_min": float(np.percentile(lat, 95)),
                }
                r = out["results"][key]
                print(f"{key:28s} up/day {r['uplinks_per_day']:7.1f} "
                      f"air {r['airtime_s_per_day']:7.1f}s "
                      f"lat {r['latency_median_min']:6.1f}/"
                      f"{r['latency_p95_min']:6.1f} min "
                      f"unheard {r['unheard_mean']:.2f}/"
                      f"{r['detected']}", flush=True)
    (RESULTS / "reporting.json").write_text(json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
