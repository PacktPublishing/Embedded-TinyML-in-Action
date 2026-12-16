#pragma once

#include <stddef.h>
#include <stdint.h>

#include "duty_cycle.h"

// What happened to one transmission attempt.
struct TxResult {
  bool sent = false;  // the radio transmitted the frame
  bool acknowledged = false;
  uint32_t airtimeUs = 0;
};

// A radio the reporting code can send through. The firmware
// depends only on this interface, so the same reporting logic
// works with LoRaWAN, BLE, or a test double.
class RadioLink {
 public:
  virtual ~RadioLink() = default;
  virtual const char *name() const = 0;
  virtual size_t maxPayload() const = 0;
  // Whether a frame may be sent now (duty cycle, connection).
  virtual bool ready(uint32_t nowMs) const = 0;
  virtual TxResult send(const uint8_t *payload, size_t length,
                        bool confirmed, uint32_t nowMs) = 0;
  // Copies a downlink received after the last uplink, if any,
  // and returns its length (0 when there was none).
  virtual size_t receive(uint8_t *, size_t) { return 0; }
};

// LoRaWAN uplinks on a simulated radio: computes the time on
// air for the spreading factor, enforces the 1% duty cycle, and
// prints the frame. `linkUp` decides whether the gateway hears
// it and acknowledges.
class VirtualLoRaLink : public RadioLink {
 public:
  explicit VirtualLoRaLink(uint8_t sf)
      : sf_(sf), duty_(0.01f) {}
  const char *name() const override { return "LoRa"; }
  size_t maxPayload() const override;
  bool ready(uint32_t nowMs) const override {
    return duty_.canSend(nowMs);
  }
  TxResult send(const uint8_t *payload, size_t length,
                bool confirmed, uint32_t nowMs) override;
  size_t receive(uint8_t *out, size_t max) override;
  void setLinkUp(bool up) { linkUp_ = up; }
  uint32_t nextSlotMs() const { return duty_.nextAllowedMs(); }
  // Queues a downlink at the simulated server. As in LoRaWAN
  // class A, each one reaches the device only in the receive
  // window after one of its uplinks, one per uplink.
  bool queueDownlink(const uint8_t *data, size_t length);
  // Downlinks still waiting at the server. LoRaWAN tells the
  // device with the FPending bit, so it can poll for them.
  size_t downlinksWaiting() const { return waiting_; }

  static constexpr size_t MAX_DOWNLINK = 104;
  static constexpr size_t SERVER_QUEUE = 96;

 private:
  struct Downlink {
    uint8_t data[MAX_DOWNLINK];
    uint8_t length;
  };
  uint8_t sf_;
  DutyCycleLimiter duty_;
  bool linkUp_ = true;
  Downlink server_[SERVER_QUEUE];
  size_t first_ = 0;
  size_t waiting_ = 0;
  // The gateway answers in RX1 on the device's sub-band, so it
  // obeys the same 1% duty cycle.
  DutyCycleLimiter gateway_{0.01f};
  uint8_t received_[MAX_DOWNLINK] = {};
  size_t receivedLength_ = 0;
};

// The same payload as a BLE advertisement: one manufacturer
// specific data field, as a gateway scanning for the device
// would receive it. Builds and prints the advertising data.
class VirtualBleLink : public RadioLink {
 public:
  const char *name() const override { return "BLE"; }
  // 31 bytes of advertising data, less 3 for the flags and 4
  // for the manufacturer data header.
  size_t maxPayload() const override { return 24; }
  bool ready(uint32_t) const override { return true; }
  TxResult send(const uint8_t *payload, size_t length,
                bool confirmed, uint32_t nowMs) override;
  // Advertising data of the last frame (AD structures).
  const uint8_t *advertisingData(size_t &length) const {
    length = advLength_;
    return adv_;
  }

 private:
  uint8_t adv_[31] = {};
  size_t advLength_ = 0;
};
