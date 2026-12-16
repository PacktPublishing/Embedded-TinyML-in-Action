#include "uplink_queue.h"

#include <string.h>

bool UplinkQueue::push(const uint8_t *payload, size_t length,
                       bool confirmed) {
  if (length > sizeof(Item::data)) return false;
  if (count_ == CAPACITY) {
    // Make room by dropping the oldest unconfirmed frame.
    size_t victim = CAPACITY;
    for (size_t k = 0; k < count_; ++k) {
      const size_t i = (head_ + k) % CAPACITY;
      if (!items_[i].confirmed) {
        victim = k;
        break;
      }
    }
    if (victim == CAPACITY) return false;  // all are alarms
    for (size_t k = victim; k + 1 < count_; ++k) {
      items_[(head_ + k) % CAPACITY] =
          items_[(head_ + k + 1) % CAPACITY];
    }
    --count_;
    ++dropped_;
  }
  Item &it = items_[(head_ + count_) % CAPACITY];
  memcpy(it.data, payload, length);
  it.length = static_cast<uint8_t>(length);
  it.confirmed = confirmed;
  it.attempts = 0;
  it.notBeforeMs = 0;
  ++count_;
  return true;
}

void UplinkQueue::popHead() {
  head_ = (head_ + 1) % CAPACITY;
  --count_;
}

bool UplinkQueue::service(RadioLink &link, uint32_t nowMs) {
  if (count_ == 0 || !link.ready(nowMs)) return false;
  Item &it = items_[head_];
  if (it.attempts > 0 &&
      static_cast<int32_t>(nowMs - it.notBeforeMs) < 0) {
    return false;  // waiting before the next attempt
  }
  const TxResult r =
      link.send(it.data, it.length, it.confirmed, nowMs);
  if (!r.sent) {
    popHead();  // cannot be sent on this link at all
    ++dropped_;
    return false;
  }
  ++it.attempts;
  if (!it.confirmed || r.acknowledged) {
    popHead();
  } else if (it.attempts >= MAX_ATTEMPTS) {
    popHead();
    ++failed_;
  } else {
    it.notBeforeMs =
        nowMs + (FIRST_BACKOFF_MS << (it.attempts - 1));
  }
  return true;
}
