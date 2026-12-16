# Chapter 11: Integrating TinyML with Low-Power Communication Protocols

This folder connects the Chapter 5 greenhouse monitor to a low-power radio. It:

- compares four reporting policies (stream every window, summary every 30 minutes, alarm changes with a heartbeat, and alarm changes with a status during alarms) on the Chapter 5 test episodes, under the EU868 1% duty cycle and packet loss
- compares a JSON alarm with an 8-byte binary frame on LoRaWAN at three spreading factors
- estimates the energy of each policy, added to the Chapter 10 deep-sleep design
- measures how the detector's threshold and confirmation rule set the number of alarm frames per day
- estimates how many monitors one LoRaWAN channel carries under each policy
- runs event-driven reporting on the ESP32: a binary codec, an event reporter, a duty-cycle limiter, and a retry queue, sending through a simulated LoRaWAN link and showing each frame as a BLE advertisement; a downlink command from the server changes the reporting intervals

The Wokwi simulator has no LoRa or BLE radio, so the firmware's `VirtualLoRaLink` computes each frame's time on air, applies the duty cycle, and prints the frame instead of transmitting it; a switch on GPIO 32 makes the gateway unreachable, and a button on GPIO 14 has the simulated server send a command, which the device receives after its next uplink, as in LoRaWAN class A. On real hardware, the same `RadioLink` interface would wrap a LoRaWAN stack such as LMIC or RadioLib, or the ESP32's BLE advertising API.

## Build

```bash
pio run -e esp32dev
```

## Run in Wokwi

```bash
wokwi-cli --timeout 120000 --scenario scenarios/sensor_stuck_report.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/link_down_retry.yaml .
wokwi-cli --timeout 120000 --scenario scenarios/server_command.yaml .
```

You can also run the build in the Wokwi web simulator: open a new ESP32 project, paste `diagram.json`, and use **Upload Firmware and Start Simulation** with a merged image (bootloader at `0x1000`, partition table at `0x8000`, application at `0x10000`). The serial log of such a run is in `model/results/esp32_wokwi_log.txt`.

## Reproduce the experiments

The experiments use the Chapter 5 dataset and model, and the Chapter 10 energy model; run those chapters first.

```bash
cd model
python radio.py             # time on air check
python reporting_sim.py     # four policies, three SFs, three loss rates
python payload_energy.py    # payload sizes and battery life
python detection_vs_traffic.py  # threshold and confirmation
python network_capacity.py  # monitors per channel
python make_figures.py
```

Every radio current and timing assumption is in `ASSUMPTIONS` in `model/radio.py`.

## Decode a frame

```bash
python tools/decode_frame.py "16 00 00 73 09 9C 7D 38"
```

## Host tests

```bash
c++ -std=gnu++11 -Itools/host_stub -Ifirmware tests/reporting_test.cpp \
  firmware/report_codec.cpp firmware/event_reporter.cpp \
  firmware/lora_airtime.cpp firmware/radio_link.cpp \
  firmware/uplink_queue.cpp -o reporting_test
./reporting_test
python tests/test_decode_frame.py
```

## Repository layout

| Path | Contents |
|---|---|
| `firmware/` | Sketch, codec, event reporter, airtime, duty cycle, radio links, uplink queue, and the Chapter 5 pipeline and detectors |
| `model/` | Radio model, policy simulation, payload and energy experiment, results, and figures |
| `tools/` | Frame decoder and desktop stubs |
| `tests/` | Host-side tests |
| `scenarios/` | Wokwi automation scenarios |
