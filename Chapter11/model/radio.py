"""LoRa time on air, LoRaWAN limits, and radio energy per message.

Time on air follows the formula in Semtech's SX1276 datasheet and LoRa
design guide (AN1200.13). Currents are datasheet values; every one is
in ASSUMPTIONS so it can be replaced with a measured value.
"""

import math

ASSUMPTIONS = {
    "supply_v": 3.3,
    # SX1276 datasheet: transmit at RFOP = 13 dBm, receive in LoRa
    # mode (band 1, 125 kHz), and sleep.
    "lora_tx_ma": 28.0,
    "lora_rx_ma": 10.3,
    "lora_sleep_ma": 0.0002,
    # ESP32 datasheet: BT/BLE transmit at 0 dBm and receive.
    "ble_tx_ma": 130.0,
    "ble_rx_ma": 100.0,
    # The ESP32 waits for the LoRaWAN receive windows in light sleep.
    "esp32_active_ma": 68.0,
    "esp32_light_sleep_ma": 0.8,
    # LoRaWAN class A: receive windows open 1 s and 2 s after the
    # uplink; a window with nothing to receive stays open for about
    # 8 preamble symbols (an assumption: measure it on your radio).
    "rx_window_symbols": 8,
    "rx2_delay_s": 2.0,
    "lorawan_overhead_bytes": 13,
    # Assumed BLE cost per advertising event, with the controller
    # already running: three channels, each about 0.4 ms on air,
    # plus radio ramp-up; set from a measurement where possible.
    "ble_event_ms": 3.0,
}

# EU863-870 maximum application payload (N) per spreading factor at
# 125 kHz, from the LoRaWAN Regional Parameters.
MAX_PAYLOAD = {7: 222, 8: 222, 9: 115, 10: 51, 11: 51, 12: 51}
DUTY_CYCLE = 0.01        # sub-band M, 868.0 to 868.6 MHz


def time_on_air(payload_bytes, sf, bw_hz=125000, cr=1, preamble=8,
                explicit_header=True, crc=True):
    """Seconds on air for one LoRa packet (coding rate 4/(4+cr))."""
    t_sym = (2 ** sf) / bw_hz
    de = 1 if (sf >= 11 and bw_hz == 125000) else 0
    h = 0 if explicit_header else 1
    num = 8 * payload_bytes - 4 * sf + 28 + 16 * crc - 20 * h
    n_payload = 8 + max(math.ceil(num / (4 * (sf - 2 * de))) *
                        (cr + 4), 0)
    return (preamble + 4.25) * t_sym + n_payload * t_sym


def lorawan_uplink(app_bytes, sf, confirmed=False, a=ASSUMPTIONS):
    """Airtime and charge (mA*s) of one LoRaWAN uplink."""
    phy = app_bytes + a["lorawan_overhead_bytes"]
    toa = time_on_air(phy, sf)
    t_sym = (2 ** sf) / 125000
    rx = 2 * a["rx_window_symbols"] * t_sym
    if confirmed:
        # The acknowledgement arrives in the first window: an empty
        # downlink of 13 bytes received in full.
        rx = time_on_air(13, sf) + a["rx_window_symbols"] * t_sym
    charge = (toa * (a["lora_tx_ma"] + a["esp32_active_ma"]) +
              rx * (a["lora_rx_ma"] + a["esp32_light_sleep_ma"]) +
              (a["rx2_delay_s"] - rx) * a["esp32_light_sleep_ma"])
    return {"phy_bytes": phy, "time_on_air_s": toa,
            "charge_mAs": charge,
            "off_time_s": toa * (1 / DUTY_CYCLE - 1),
            "fits": app_bytes <= MAX_PAYLOAD[sf]}


if __name__ == "__main__":
    for sf in (7, 9, 12):
        print(sf, round(1000 * time_on_air(13, sf), 1), "ms for 13 B")
