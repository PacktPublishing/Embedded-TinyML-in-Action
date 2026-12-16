#include "radio_link.h"

#include <Arduino.h>

#include "lora_airtime.h"

namespace {

void printHex(const uint8_t *data, size_t length) {
  // Long frames are shortened to their first bytes.
  const size_t shown = length > 12 ? 3 : length;
  for (size_t i = 0; i < shown; ++i) {
    Serial.printf("%02X", data[i]);
    if (i + 1 < shown) Serial.print(" ");
  }
  if (shown < length) {
    Serial.printf(" ... (%u B)", static_cast<unsigned>(length));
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
  r.airtimeUs =
      loraTimeOnAirUs(length + LORAWAN_OVERHEAD_BYTES, sf_);
  duty_.record(nowMs, (r.airtimeUs + 999) / 1000);
  r.sent = true;
  r.acknowledged = confirmed && linkUp_;
  Serial.printf("  TX LoRa SF%u %u B %s, %lu ms on air: ", sf_,
                static_cast<unsigned>(length),
                confirmed ? "confirmed" : "unconfirmed",
                static_cast<unsigned long>(r.airtimeUs / 1000));
  printHex(payload, length);
  Serial.println(confirmed
                     ? (r.acknowledged ? " [ACK]" : " [no ACK]")
                     : "");
  if (linkUp_ && waiting_ > 0 && gateway_.canSend(nowMs)) {
    // Delivered in a receive window after this uplink.
    const Downlink &d = server_[first_];
    const uint32_t downUs =
        loraTimeOnAirUs(d.length + LORAWAN_OVERHEAD_BYTES, sf_);
    gateway_.record(nowMs, (downUs + 999) / 1000);
    for (size_t i = 0; i < d.length; ++i)
      received_[i] = d.data[i];
    receivedLength_ = d.length;
    first_ = (first_ + 1) % SERVER_QUEUE;
    --waiting_;
    Serial.print("  RX LoRa downlink: ");
    printHex(received_, receivedLength_);
    Serial.println();
  }
  return r;
}

size_t VirtualLoRaLink::receive(uint8_t *out, size_t max) {
  const size_t n = receivedLength_ <= max ? receivedLength_ : 0;
  for (size_t i = 0; i < n; ++i) out[i] = received_[i];
  receivedLength_ = 0;
  return n;
}

bool VirtualLoRaLink::queueDownlink(const uint8_t *data,
                                    size_t length) {
  if (length > MAX_DOWNLINK || waiting_ == SERVER_QUEUE) {
    return false;
  }
  Downlink &d = server_[(first_ + waiting_) % SERVER_QUEUE];
  for (size_t i = 0; i < length; ++i) d.data[i] = data[i];
  d.length = static_cast<uint8_t>(length);
  ++waiting_;
  return true;
}

TxResult VirtualBleLink::send(const uint8_t *payload,
                              size_t length, bool, uint32_t) {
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
