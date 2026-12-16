#include "radio_link.h"

#include <Arduino.h>

#include "lora_airtime.h"

namespace {

void printHex(const uint8_t *data, size_t length) {
  for (size_t i = 0; i < length; ++i) {
    Serial.printf("%02X", data[i]);
    if (i + 1 < length) Serial.print(" ");
  }
}

}  // namespace

size_t VirtualLoRaLink::maxPayload() const {
  return loraMaxPayload(sf_);
}

TxResult VirtualLoRaLink::send(const uint8_t *payload,
                               size_t length, bool confirmed,
                               uint32_t nowMs) {
  TxResult r;
  if (length > maxPayload() || !duty_.canSend(nowMs)) return r;
  r.airtimeUs = loraTimeOnAirUs(
      length + LORAWAN_OVERHEAD_BYTES, sf_);
  duty_.record(nowMs, (r.airtimeUs + 999) / 1000);
  r.sent = true;
  r.acknowledged = confirmed && linkUp_;
  Serial.printf("  TX LoRa SF%u %u B %s, %lu ms on air: ", sf_,
                static_cast<unsigned>(length),
                confirmed ? "confirmed" : "unconfirmed",
                static_cast<unsigned long>(r.airtimeUs / 1000));
  printHex(payload, length);
  Serial.println(confirmed ? (r.acknowledged ? " [ACK]"
                                             : " [no ACK]")
                           : "");
  return r;
}

TxResult VirtualBleLink::send(const uint8_t *payload,
                              size_t length, bool,
                              uint32_t) {
  TxResult r;
  if (length > maxPayload()) return r;
  // Flags AD structure: LE General Discoverable, no BR/EDR.
  adv_[0] = 2;
  adv_[1] = 0x01;
  adv_[2] = 0x06;
  // Manufacturer specific data: company ID 0xFFFF, which the
  // Bluetooth SIG reserves for testing, then the frame.
  adv_[3] = static_cast<uint8_t>(3 + length);
  adv_[4] = 0xFF;
  adv_[5] = 0xFF;
  adv_[6] = 0xFF;
  for (size_t i = 0; i < length; ++i) adv_[7 + i] = payload[i];
  advLength_ = 7 + length;
  r.sent = true;
  Serial.print("  ADV BLE: ");
  printHex(adv_, advLength_);
  Serial.println();
  return r;
}
