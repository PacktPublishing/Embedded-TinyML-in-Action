#include "persistent_storage.h"

#include <string.h>

#if defined(ARDUINO_ARCH_ESP32)

#include <Preferences.h>
#include <esp_partition.h>

namespace {
const esp_partition_t *partition = nullptr;
Preferences prefs;
}  // namespace

bool Storage::begin() {
  partition = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA,
      ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  prefs.begin("greenhouse", false);
  return partition != nullptr &&
         partition->size >= SLOTS * SLOT_BYTES;
}

bool Storage::eraseSlot(uint8_t slot) {
  return partition && slot < SLOTS &&
         esp_partition_erase_range(partition, slot * SLOT_BYTES,
                                   SLOT_BYTES) == ESP_OK;
}

bool Storage::writeSlot(uint8_t slot, size_t offset,
                        const uint8_t *data, size_t length) {
  if (!partition || slot >= SLOTS ||
      offset + length > SLOT_BYTES) {
    return false;
  }
  return esp_partition_write(partition,
                             slot * SLOT_BYTES + offset, data,
                             length) == ESP_OK;
}

bool Storage::readSlot(uint8_t slot, size_t offset,
                       uint8_t *data, size_t length) const {
  if (!partition || slot >= SLOTS ||
      offset + length > SLOT_BYTES) {
    return false;
  }
  return esp_partition_read(partition,
                            slot * SLOT_BYTES + offset, data,
                            length) == ESP_OK;
}

bool Storage::saveRecord(const char *key, const void *data,
                         size_t length) {
  return prefs.putBytes(key, data, length) == length;
}

bool Storage::loadRecord(const char *key, void *data,
                         size_t length) const {
  return prefs.getBytesLength(key) == length &&
         prefs.getBytes(key, data, length) == length;
}

void Storage::wipe() {
  for (uint8_t i = 0; i < SLOTS; ++i) eraseSlot(i);
  prefs.clear();
}

void Storage::corrupt(uint8_t, size_t) {}

#else  // desktop

#include <map>
#include <string>
#include <vector>

namespace {
uint8_t flash[Storage::SLOTS][Storage::SLOT_BYTES];
std::map<std::string, std::vector<uint8_t> > records;
}  // namespace

bool Storage::begin() { return true; }

bool Storage::eraseSlot(uint8_t slot) {
  if (slot >= SLOTS) return false;
  memset(flash[slot], 0xFF, SLOT_BYTES);
  return true;
}

bool Storage::writeSlot(uint8_t slot, size_t offset,
                        const uint8_t *data, size_t length) {
  if (slot >= SLOTS || offset + length > SLOT_BYTES)
    return false;
  // Flash programming can only clear bits.
  for (size_t i = 0; i < length; ++i) {
    flash[slot][offset + i] &= data[i];
  }
  return true;
}

bool Storage::readSlot(uint8_t slot, size_t offset,
                       uint8_t *data, size_t length) const {
  if (slot >= SLOTS || offset + length > SLOT_BYTES)
    return false;
  memcpy(data, flash[slot] + offset, length);
  return true;
}

bool Storage::saveRecord(const char *key, const void *data,
                         size_t length) {
  const uint8_t *p = static_cast<const uint8_t *>(data);
  records[key].assign(p, p + length);
  return true;
}

bool Storage::loadRecord(const char *key, void *data,
                         size_t length) const {
  auto it = records.find(key);
  if (it == records.end() || it->second.size() != length) {
    return false;
  }
  memcpy(data, it->second.data(), length);
  return true;
}

void Storage::wipe() {
  for (uint8_t i = 0; i < SLOTS; ++i) eraseSlot(i);
  records.clear();
}

void Storage::corrupt(uint8_t slot, size_t offset) {
  if (slot < SLOTS && offset < SLOT_BYTES)
    flash[slot][offset] ^= 0x10;
}

#endif
