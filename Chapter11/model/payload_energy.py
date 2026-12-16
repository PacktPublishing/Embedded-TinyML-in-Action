"""Experiments 2 and 3: payload encoding, and the energy of each
reporting policy.

Payload: the same alarm as JSON text and as the 8-byte binary frame of
firmware/report_codec.h, sent over LoRaWAN at three spreading factors.

Energy: the radio charge per day of each policy (results/reporting.json)
added to the Chapter 10 deep-sleep design at 30-second sampling, and
the same messages sent as BLE advertisements instead. Every
assumption is in radio.ASSUMPTIONS or below.
"""

import json

from common import BOOK, RESULTS
from radio import ASSUMPTIONS, MAX_PAYLOAD, lorawan_uplink

JSON_ALARM = ('{"device":"greenhouse-01","time":"2026-12-15T13:35:00Z",'
              '"event":"alarm","source":"autoencoder","score":0.1179,'
              '"t_mean":25.20,"rh_mean":63.4}')
BINARY_ALARM = 8

# BLE: each message is sent as a burst of advertising events, so that
# a gateway scanning part of the time still receives it. Starting the
# Bluetooth controller after deep sleep is assumed to keep the ESP32
# awake for the given time: measure it on your board.
BLE_EVENTS_PER_MESSAGE = 10
BLE_START_S = {"short": 0.1, "long": 0.5}


def ble_message_mAs(start_s, a=ASSUMPTIONS):
    events = BLE_EVENTS_PER_MESSAGE * a["ble_event_ms"] / 1000
    return start_s * a["esp32_active_ma"] + events * a["ble_tx_ma"]


def main():
    ch10 = json.loads((BOOK / "Chapter10/model/results/energy.json")
                      .read_text())
    base = ch10["designs"]["30s|deep_sleep|cpu_high|boot_short"]
    base_mas = sum(base["charge_mAs_per_day"].values())
    battery = ch10["assumptions"]["battery_mah"]
    rep = json.loads((RESULTS / "reporting.json").read_text())

    payload = {}
    for name, size in (("json", len(JSON_ALARM)),
                       ("binary", BINARY_ALARM)):
        for sf in (7, 9, 12):
            info = lorawan_uplink(size, sf)
            payload[f"{name}|sf{sf}"] = {
                "bytes": size, "fits": size <= MAX_PAYLOAD[sf],
                "time_on_air_s": info["time_on_air_s"],
                "off_time_s": info["off_time_s"],
                "charge_mAs": info["charge_mAs"]}
            print(name, size, sf, payload[f"{name}|sf{sf}"])

    energy = {"baseline_mA": base["average_current_mA"],
              "baseline_days": base["battery_days"]}
    for key, r in rep["results"].items():
        if not key.endswith("loss0.0"):
            continue
        policy, sf = key.split("|")[:2]
        total = base_mas + r["charge_mAs_per_day"]
        avg = total / 86400.0
        energy[f"{policy}|{sf}"] = {
            "radio_mAs_per_day": r["charge_mAs_per_day"],
            "radio_share": r["charge_mAs_per_day"] / total,
            "average_mA": avg,
            "battery_days": battery / avg / 24.0}
        print(policy, sf, round(avg, 4), round(battery / avg / 24))
    for policy in ("stream", "summary", "event", "event_status"):
        ups = rep["results"][f"{policy}|sf9|loss0.0"]["uplinks_per_day"]
        for k, start in BLE_START_S.items():
            mas = ups * ble_message_mAs(start)
            avg = (base_mas + mas) / 86400.0
            energy[f"{policy}|ble_{k}"] = {
                "radio_mAs_per_day": mas, "average_mA": avg,
                "battery_days": battery / avg / 24.0}
    out = {"json_alarm": JSON_ALARM, "payload": payload,
           "energy": energy,
           "ble": {"events_per_message": BLE_EVENTS_PER_MESSAGE,
                   "start_s": BLE_START_S,
                   "message_mAs": {k: ble_message_mAs(v)
                                   for k, v in BLE_START_S.items()}},
           "assumptions": ASSUMPTIONS}
    (RESULTS / "payload_energy.json").write_text(
        json.dumps(out, indent=2))


if __name__ == "__main__":
    main()
