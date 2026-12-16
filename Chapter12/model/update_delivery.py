"""What it costs to deliver new settings or a new model over LoRaWAN.

A class A device hears the server only in the two receive windows
after one of its own uplinks. The Chapter 12 firmware therefore sends
a one-byte poll whenever the server has more downlinks waiting (the
LoRaWAN FPending bit), and each poll collects one fragment. This
script uses the Chapter 11 radio model to work out, for the version 2
package (results/update_package.json) and for a settings command:

  - how many fragments the package needs at each spreading factor
  - the airtime the gateway spends sending them; in RX1 the gateway
    answers on the device's sub-band, which allows a 1% duty cycle
  - how long the transfer takes: the device polls as soon as its
    1% duty cycle allows, and if the gateway is still waiting out its
    own 1% duty cycle, polls again a minute later (as the firmware
    does)
  - the device's charge, against the Chapter 10 daily budget
  - how long it would take with no polling, one fragment after each
    of the four health frames a day
"""

import json

from common import RESULTS, radio, save_json

A = radio.ASSUMPTIONS
FRAGMENT_HEADER = 2          # command and fragment number
MAX_FRAGMENT = 100           # firmware: ModelStore::FRAGMENT_BYTES
SETTINGS_BYTES = 9
POLL_BYTES = 1
HEALTH_PER_DAY = 4           # 6-hourly health frames
POLL_RETRY_S = 60            # firmware: POLL_RETRY_MS
# Chapter 10: deep sleep, 30 s sampling, 0.303 mA on average.
DAILY_CHARGE_MAS = 0.303 * 86400
BATTERY_MAH = 2000


def downlink(app_bytes, sf):
    phy = app_bytes + A["lorawan_overhead_bytes"]
    return radio.time_on_air(phy, sf)


def transfer(package_bytes, sf):
    frag = min(MAX_FRAGMENT, radio.MAX_PAYLOAD[sf] - FRAGMENT_HEADER)
    n = -(-package_bytes // frag)
    poll = radio.lorawan_uplink(POLL_BYTES, sf)
    down = downlink(frag + FRAGMENT_HEADER, sf)
    # Per fragment: polls until the gateway may answer, then the
    # fragment received in RX1 instead of an empty window.
    device_gap = poll["time_on_air_s"] / radio.DUTY_CYCLE
    gateway_gap = down / radio.DUTY_CYCLE
    extra = 0
    if gateway_gap > device_gap:
        extra = -(-(gateway_gap - device_gap) // POLL_RETRY_S)
    gap = device_gap + extra * POLL_RETRY_S
    polls = 1 + extra
    charge = (polls * poll["charge_mAs"] +
              down * (A["lora_rx_ma"] + A["esp32_light_sleep_ma"]))
    total_charge = n * charge
    return {
        "sf": sf, "fragment_bytes": frag, "fragments": n,
        "fits_firmware": frag == MAX_FRAGMENT and n <= 64,
        "gateway_airtime_s": n * down,
        "device_airtime_s": n * poll["time_on_air_s"],
        "polls_per_fragment": polls,
        "seconds_per_fragment": gap,
        "minutes": n * gap / 60,
        "limited_by": "gateway" if gateway_gap > device_gap
                      else "device",
        "device_charge_mAs": total_charge,
        "days_of_budget": total_charge / DAILY_CHARGE_MAS,
        "battery_share_pct": 100 * total_charge /
                             (BATTERY_MAH * 3600),
        "days_without_polling": (n + 1) / HEALTH_PER_DAY,
    }


def main():
    pkg = json.loads((RESULTS / "update_package.json").read_text())
    size = pkg["package_bytes"]
    out = {"package_bytes": size, "model_bytes": pkg["model_bytes"],
           "settings_bytes": SETTINGS_BYTES, "model": {},
           "settings": {}}
    for sf in (7, 9, 12):
        out["model"][sf] = transfer(size, sf)
        d = downlink(SETTINGS_BYTES, sf)
        out["settings"][sf] = {
            "gateway_airtime_s": d,
            "device_charge_mAs":
                d * (A["lora_rx_ma"] + A["esp32_light_sleep_ma"]),
        }
        m = out["model"][sf]
        print(f"SF{sf}: {m['fragments']} x {m['fragment_bytes']} B, "
              f"gateway {m['gateway_airtime_s']:.1f} s on air, "
              f"{m['polls_per_fragment']} polls each, "
              f"{m['minutes']:.0f} min "
              f"({m['limited_by']}), device "
              f"{m['device_charge_mAs']:.0f} mA*s = "
              f"{m['days_of_budget']:.2f} days of budget; "
              f"settings {1000 * d:.0f} ms")
    save_json("update_delivery.json", out)


if __name__ == "__main__":
    main()
