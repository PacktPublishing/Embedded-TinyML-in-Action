"""A year in the greenhouse: four ways to keep the detector valid.

The Chapter 5 monitor (INT8 autoencoder OR range threshold, two-window
confirmation) was trained on a single season. This script deploys it in
late April (day 110) and follows it for 52 weeks while the outside
climate changes, comparing four strategies:

  frozen       the factory model, threshold and range, never changed
  recalibrate  the device recomputes its own threshold and range each
               week from histograms of the last four weeks of its own
               windows, inside a fixed safety envelope (firmware:
               threshold_calibrator.cpp)
  server       a server computes the same values from a reference
               unit that streams its features, and sends them each
               week in one downlink
  update       every four weeks the server retrains the autoencoder
               on the reference unit's last four weeks and sends the
               new model, scaler, threshold and range
  update_recal the same updates, and between them the device
               recalibrates weekly from its own windows scored by
               the current model, as the Chapter 12 firmware does

Each week is scored on the device's normal week (false alarms) and on
eight fault episodes of that week (detection).
"""

import numpy as np
import pandas as pd

from common import ROOT, ch5, deployed, save_json

UPDATES = ROOT / "updates"

FEATURES = ch5.FEATURES
DEPLOY_WEEK = 15            # days 105 to 111: the training season
HISTORY_WEEKS = 4
UPDATE_EVERY = 4            # weeks between model updates

# Safety envelope set by the grower: learned limits must stay inside
# it, so a learned range can never hide conditions that harm the crop.
ENVELOPE = {"t_mean": (10.0, 35.0), "rh_mean": (30.0, 95.0)}
RANGE_MARGIN = {"t_mean": 1.0, "rh_mean": 3.0}
RANGE_QUANTILES = (0.1, 99.9)

# Histograms used by the firmware. Score bins are logarithmic.
SCORE_BINS = np.logspace(-3, 1, 97)          # 96 bins, 1e-3 to 10
T_BINS = np.linspace(0.0, 50.0, 101)         # 0.5 C
RH_BINS = np.linspace(0.0, 100.0, 101)       # 1 %RH


def hist_quantile(values, edges, q, upper):
    """Quantile from a fixed-bin histogram, as the firmware computes it:
    the upper edge of the bin that holds the q-th percentile (or the
    lower edge, for low quantiles)."""
    counts, _ = np.histogram(np.clip(values, edges[0], edges[-1]),
                             edges)
    if counts.sum() == 0:
        return None
    target = q / 100.0 * counts.sum()
    k = int(np.searchsorted(np.cumsum(counts), target))
    k = min(k, len(counts) - 1)
    return float(edges[k + 1] if upper else edges[k])


def limits_from(t, rh, quantile):
    out = {}
    for name, v in (("t_mean", t), ("rh_mean", rh)):
        lo = quantile(name, v, RANGE_QUANTILES[0], False)
        hi = quantile(name, v, RANGE_QUANTILES[1], True)
        env = ENVELOPE[name]
        lo = max(env[0], lo - RANGE_MARGIN[name])
        hi = min(env[1], hi + RANGE_MARGIN[name])
        out[name] = [lo, hi]
    return out


def device_quantile(name, values, q, upper):
    edges = T_BINS if name == "t_mean" else RH_BINS
    return hist_quantile(values, edges, q, upper)


def exact_quantile(name, values, q, upper):
    return float(np.percentile(values, q))


def scores(blob, mean, scale, frame):
    x = ((frame[FEATURES].to_numpy(np.float32) - mean) / scale)
    return ch5.tflite_scores(blob, x.astype(np.float32))


def range_alarm(frame, limits):
    t, rh = limits["t_mean"], limits["rh_mean"]
    return ((frame.t_mean < t[0]) | (frame.t_mean > t[1]) |
            (frame.rh_mean < rh[0]) | (frame.rh_mean > rh[1])).values


def retrain(ref):
    """Server-side update: the Chapter 5 architecture and training,
    on the reference unit's last four weeks (three to train, the
    latest week to validate and set the threshold)."""
    weeks = sorted(ref.order.unique())
    train = ref[ref.order.isin(weeks[:-1])]
    val = ref[ref.order == weeks[-1]]
    mean = train[FEATURES].to_numpy(np.float32).mean(axis=0)
    scale = train[FEATURES].to_numpy(np.float32).std(axis=0)
    scale[scale < 1e-6] = 1.0
    xt = ((train[FEATURES].to_numpy(np.float32) - mean) / scale)
    xv = ((val[FEATURES].to_numpy(np.float32) - mean) / scale)
    model = ch5.build_autoencoder(32, 6, seed=1)
    ch5.train_autoencoder(model, xt.astype(np.float32),
                          xv.astype(np.float32), seed=1)
    blob = ch5.to_tflite_int8(model, xt.astype(np.float32))
    threshold = ch5.threshold_from(
        ch5.tflite_scores(blob, xv.astype(np.float32)))
    limits = limits_from(train.t_mean.values, train.rh_mean.values,
                         exact_quantile)
    return {"blob": blob, "mean": mean, "scale": scale,
            "threshold": threshold, "range": limits}


def season_of(week):
    if 9 <= week <= 21:
        return "spring"
    if 22 <= week <= 34:
        return "summer"
    if 35 <= week <= 47:
        return "autumn"
    return "winter"


def main():
    data = pd.read_csv(ROOT / "season_dataset.csv")
    # Deployment order: week 15 first, wrapping round to week 14.
    data["order"] = (data.week - DEPLOY_WEEK) % 52
    factory = deployed()
    fmean = np.array(factory["mean"], np.float32)
    fscale = np.array(factory["scale"], np.float32)

    device = data[data.split == "device"]
    reference = data[data.split == "reference"]
    faults = data[data.split == "fault"]
    scored = pd.concat([device, faults])
    factory_scores = scores(factory["blob"], fmean, fscale, data)
    data["factory_score"] = factory_scores

    alarms = {s: np.zeros(len(data), bool) for s in
              ("frozen", "recalibrate", "server", "update",
               "update_recal")}
    log = {s: [] for s in alarms}
    model = dict(factory, mean=fmean, scale=fscale)
    updates = []
    UPDATES.mkdir(exist_ok=True)
    own_scores = {}   # deployment week -> device scores, this model

    for order in range(52):
        rows = (data.order == order) & data.split.isin(
            ["device", "fault"])
        week = data[rows]
        history = data[(data.order >= order - HISTORY_WEEKS) &
                       (data.order < order)]
        own = history[history.split == "device"]
        ref = history[history.split == "reference"]
        fs = data.factory_score.values[rows.values]

        # 1. Frozen.
        a = (fs > factory["threshold"]) | range_alarm(
            week, factory["range"])
        alarms["frozen"][rows.values] = a
        log["frozen"].append({"threshold": factory["threshold"],
                              "range": factory["range"]})

        # 2. On-device recalibration from its own histograms.
        if len(own):
            thr = hist_quantile(own.factory_score.values, SCORE_BINS,
                                ch5.THRESHOLD_PERCENTILE, True)
            lim = limits_from(own.t_mean.values, own.rh_mean.values,
                              device_quantile)
        else:
            thr, lim = factory["threshold"], factory["range"]
        alarms["recalibrate"][rows.values] = (
            (fs > thr) | range_alarm(week, lim))
        log["recalibrate"].append({"threshold": thr, "range": lim})

        # 3. Server thresholds from the reference unit.
        if len(ref):
            thr = ch5.threshold_from(ref.factory_score.values)
            lim = limits_from(ref.t_mean.values, ref.rh_mean.values,
                              exact_quantile)
        else:
            thr, lim = factory["threshold"], factory["range"]
        alarms["server"][rows.values] = (
            (fs > thr) | range_alarm(week, lim))
        log["server"].append({"threshold": thr, "range": lim})

        # 4. Model update every four weeks.
        if order >= HISTORY_WEEKS and order % UPDATE_EVERY == 0:
            model = retrain(ref)
            own_scores = {}
            (UPDATES / f"week{order:02d}.tflite").write_bytes(
                model["blob"])
            save_json(f"../updates/week{order:02d}.json", {
                "mean": [float(v) for v in model["mean"]],
                "scale": [float(v) for v in model["scale"]],
                "threshold": float(model["threshold"]),
                "range": model["range"]})
            updates.append({"order": order,
                            "week": int(week.week.iloc[0]),
                            "threshold": model["threshold"],
                            "range": model["range"],
                            "bytes": len(model["blob"])})
            print(f"update at deployment week {order}: "
                  f"threshold {model['threshold']:.4f}, "
                  f"range {model['range']}", flush=True)
        us = scores(model["blob"], model["mean"], model["scale"],
                    week)
        alarms["update"][rows.values] = (
            (us > model["threshold"]) |
            range_alarm(week, model["range"]))
        log["update"].append({"threshold": float(model["threshold"]),
                              "range": model["range"]})

        # 5. Updates, with weekly recalibration in between.
        if own_scores:
            hist = pd.concat([v for v in own_scores.values()])
            thr = hist_quantile(hist.score.values, SCORE_BINS,
                                ch5.THRESHOLD_PERCENTILE, True)
            lim = limits_from(hist.t_mean.values, hist.rh_mean.values,
                              device_quantile)
        else:
            thr, lim = float(model["threshold"]), model["range"]
        alarms["update_recal"][rows.values] = (
            (us > thr) | range_alarm(week, lim))
        log["update_recal"].append({"threshold": thr, "range": lim})
        is_dev = (week.split == "device").values
        own_scores[order] = pd.DataFrame({
            "score": us[is_dev], "t_mean": week.t_mean.values[is_dev],
            "rh_mean": week.rh_mean.values[is_dev]})
        if len(own_scores) > HISTORY_WEEKS:
            del own_scores[min(own_scores)]

    # Score each strategy by week and by season.
    scored = data[data.split.isin(["device", "fault"])].copy()
    weekly, seasonal, overall = {}, {}, {}
    for s, a in alarms.items():
        frame = scored.assign(_a=a[scored.index.values])
        weekly[s] = []
        for order in range(52):
            wk = frame[frame.order == order]
            r = ch5.evaluate(wk, wk._a.values)
            det = sum(r[c]["detected"] for c in ch5.CONDITIONS)
            eps = sum(r[c]["episodes"] for c in ch5.CONDITIONS)
            weekly[s].append({
                "order": order, "week": int(wk.week.iloc[0]),
                "false_alarms_per_day": r["false_alarms_per_day"],
                "detected": det, "episodes": eps})
        for name in ("spring", "summer", "autumn", "winter"):
            part = frame[frame.week.map(season_of) == name]
            seasonal.setdefault(s, {})[name] = ch5.evaluate(
                part, part._a.values)
        overall[s] = ch5.evaluate(frame, frame._a.values)
        r = overall[s]
        print(s, f"FA/day {r['false_alarms_per_day']:.3f}",
              {c: (r[c]['detected'], r[c]['episodes'])
               for c in ch5.CONDITIONS}, flush=True)

    shift = (data[data.split == "device"].groupby("week").t_mean
             .mean().to_dict())
    save_json("drift_year.json", {
        "deploy_week": DEPLOY_WEEK,
        "envelope": ENVELOPE,
        "weekly": weekly, "seasonal": seasonal, "overall": overall,
        "settings": {s: [{"threshold": float(x["threshold"]),
                          "range": x["range"]} for x in log[s]]
                     for s in log},
        "updates": updates,
        "device_t_mean_by_week": {int(k): float(v)
                                  for k, v in shift.items()},
    })


if __name__ == "__main__":
    main()
