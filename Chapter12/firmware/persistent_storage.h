#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model_package.h"

// Where the device keeps what must survive a reset: two model
// slots in a flash data partition, and small records (the
// update state, the calibration histograms) in non-volatile
// storage. On the ESP32 these are the "spiffs" data partition
// and NVS; the desktop build keeps them in memory, so a
// simulated reset keeps them as a real one would.
class Storage {
 public:
  static constexpr uint8_t SLOTS = 2;
  static constexpr size_t SLOT_BYTES =
      8192;  // two flash sectors

  bool begin();
  bool eraseSlot(uint8_t slot);
  bool writeSlot(uint8_t slot, size_t offset,
                 const uint8_t *data, size_t length);
  bool readSlot(uint8_t slot, size_t offset, uint8_t *data,
                size_t length) const;
  bool saveRecord(const char *key, const void *data,
                  size_t length);
  bool loadRecord(const char *key, void *data,
                  size_t length) const;

  // Erases everything: slots and records.
  void wipe();
  // Desktop tests only: damage a stored byte, as a failing
  // flash cell or an interrupted write would.
  void corrupt(uint8_t slot, size_t offset);
};
