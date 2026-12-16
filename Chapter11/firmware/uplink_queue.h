#pragma once

#include <stddef.h>
#include <stdint.h>

#include "radio_link.h"

// Holds frames until the radio may send them, and retries
// confirmed frames that were not acknowledged, waiting 1, 2,
// then 4 minutes between attempts so that a short outage does
// not use up every attempt. Unconfirmed frames are sent once.
// When the queue is full, the oldest unconfirmed frame is
// dropped first, so alarms are kept.
class UplinkQueue {
 public:
  static constexpr size_t CAPACITY = 8;
  static constexpr uint8_t MAX_ATTEMPTS = 4;
  static constexpr uint32_t FIRST_BACKOFF_MS = 60000;

  bool push(const uint8_t *payload, size_t length,
            bool confirmed);
  // Sends the frame at the head of the queue if the link is
  // ready. Returns true if a transmission was attempted.
  bool service(RadioLink &link, uint32_t nowMs);
  size_t size() const { return count_; }
  uint32_t dropped() const { return dropped_; }
  uint32_t failed() const { return failed_; }

 private:
  struct Item {
    uint8_t data[28];
    uint8_t length = 0;
    bool confirmed = false;
    uint8_t attempts = 0;
    uint32_t notBeforeMs = 0;
  };
  void popHead();
  Item items_[CAPACITY];
  size_t head_ = 0;
  size_t count_ = 0;
  uint32_t dropped_ = 0;  // removed to make room
  uint32_t failed_ = 0;   // confirmed, never acknowledged
};
