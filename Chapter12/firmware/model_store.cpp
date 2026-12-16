#include "model_store.h"

#include <string.h>

namespace {
const char *KEY = "store";
}

bool ModelStore::begin() {
  storage_.begin();
  State loaded;
  if (storage_.loadRecord(KEY, &loaded, sizeof(loaded))) {
    state_ = loaded;
  }
  if (state_.resets < 0xFF) ++state_.resets;
  bool dropped = false;
  if (state_.candidate != FACTORY &&
      ++state_.pendingBoots >= MAX_PENDING_BOOTS) {
    state_.candidate = FACTORY;
    state_.shadowLeft = 0;
    ++state_.rejected;
    dropped = true;
  }
  save();
  return dropped;
}

uint8_t ModelStore::targetSlot() const {
  return state_.active == 0 ? 1 : 0;
}

bool ModelStore::beginUpdate(uint16_t version, uint16_t length,
                             uint32_t crc) {
  const size_t fragments =
      (length + FRAGMENT_BYTES - 1) / FRAGMENT_BYTES;
  if (length < ModelPackage::MANIFEST_BYTES ||
      length > Storage::SLOT_BYTES ||
      fragments > MAX_FRAGMENTS) {
    return false;
  }
  // A new update replaces any candidate still in shadow.
  state_.candidate = FACTORY;
  state_.shadowLeft = 0;
  save();
  receiving_ = storage_.eraseSlot(targetSlot());
  version_ = version;
  length_ = length;
  crc_ = crc;
  memset(received_, 0, sizeof(received_));
  return receiving_;
}

bool ModelStore::addFragment(uint8_t index, const uint8_t *data,
                             size_t length) {
  if (!receiving_) return false;
  const size_t offset =
      static_cast<size_t>(index) * FRAGMENT_BYTES;
  const size_t expected = offset + FRAGMENT_BYTES <= length_
                              ? FRAGMENT_BYTES
                              : length_ - offset;
  if (offset >= length_ || length != expected) return false;
  const uint8_t bit = static_cast<uint8_t>(1u << (index % 8));
  if (received_[index / 8] & bit) return true;  // a repeat
  if (!storage_.writeSlot(targetSlot(), offset, data, length)) {
    return false;
  }
  received_[index / 8] |= bit;
  return true;
}

bool ModelStore::complete() const {
  return receiving_ && missing() == 0;
}

uint8_t ModelStore::missing() const {
  if (!receiving_) return 0;
  const size_t fragments =
      (length_ + FRAGMENT_BYTES - 1) / FRAGMENT_BYTES;
  uint8_t count = 0;
  for (size_t i = 0; i < fragments; ++i) {
    if (!(received_[i / 8] & (1u << (i % 8)))) ++count;
  }
  return count;
}

ModelPackage::Check ModelStore::checkPackage(
    ModelPackage::Manifest &m) {
  using ModelPackage::Check;
  if (!complete()) return Check::INCOMPLETE;
  // The whole package, read back from flash in small pieces.
  uint32_t crc = 0xFFFFFFFFu;
  uint8_t buffer[64];
  for (size_t done = 0; done < length_;) {
    const size_t n = length_ - done < sizeof(buffer)
                         ? length_ - done
                         : sizeof(buffer);
    storage_.readSlot(targetSlot(), done, buffer, n);
    for (size_t i = 0; i < n; ++i) {
      crc ^= buffer[i];
      for (int b = 0; b < 8; ++b) {
        crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
      }
    }
    done += n;
  }
  if (~crc != crc_) return Check::PACKAGE_CRC;
  uint8_t manifest[ModelPackage::MANIFEST_BYTES];
  storage_.readSlot(targetSlot(), 0, manifest,
                    sizeof(manifest));
  Check c = ModelPackage::decodeManifest(manifest, length_, m);
  if (c != Check::OK) return c;
  if (m.version != version_) return Check::MANIFEST;
  const DetectionSettings &s = m.settings;
  if (!(s.aeThreshold > 0.0f) ||
      s.tMin < SafetyEnvelope::T_MIN ||
      s.tMax > SafetyEnvelope::T_MAX ||
      s.rhMin < SafetyEnvelope::RH_MIN ||
      s.rhMax > SafetyEnvelope::RH_MAX) {
    return Check::ENVELOPE;
  }
  return Check::OK;  // model CRC is checked by load()
}

ModelPackage::Check ModelStore::load(uint8_t slot,
                                     ModelPackage::Manifest &m,
                                     uint8_t *model,
                                     size_t capacity) {
  using ModelPackage::Check;
  uint8_t manifest[ModelPackage::MANIFEST_BYTES];
  if (!storage_.readSlot(slot, 0, manifest, sizeof(manifest))) {
    return Check::MANIFEST;
  }
  Check c = ModelPackage::decodeManifest(
      manifest, Storage::SLOT_BYTES, m);
  if (c != Check::OK) return c;
  if (m.modelLength > capacity ||
      !storage_.readSlot(slot, ModelPackage::MANIFEST_BYTES,
                         model, m.modelLength)) {
    return Check::MANIFEST;
  }
  if (crc32(model, m.modelLength) != m.modelCrc) {
    return Check::MODEL_CRC;
  }
  return Check::OK;
}

void ModelStore::startShadow() {
  receiving_ = false;
  state_.candidate = targetSlot();
  state_.candidateVersion = version_;
  state_.shadowLeft = SHADOW_WINDOWS;
  state_.activeAlarms = 0;
  state_.candidateAlarms = 0;
  state_.pendingBoots = 0;
  state_.lastCheck = 0;
  save();
}

void ModelStore::refuse(ModelPackage::Check why) {
  receiving_ = false;
  state_.lastCheck = static_cast<uint8_t>(why);
  ++state_.rejected;
  save();
}

ModelStore::Outcome ModelStore::shadowWindow(
    bool activeRaised, bool candidateRaised,
    bool candidateFailed) {
  if (state_.candidate == FACTORY) return Outcome::NONE;
  if (candidateFailed) {
    state_.candidate = FACTORY;
    state_.shadowLeft = 0;
    state_.lastCheck =
        static_cast<uint8_t>(ModelPackage::Check::LOAD);
    ++state_.rejected;
    save();
    return Outcome::REJECTED;
  }
  if (activeRaised && state_.activeAlarms < 0xFF) {
    ++state_.activeAlarms;
  }
  if (candidateRaised && state_.candidateAlarms < 0xFF) {
    ++state_.candidateAlarms;
  }
  if (--state_.shadowLeft > 0) {
    // Saving every window would wear the flash: save hourly.
    if (state_.shadowLeft % 12 == 0) save();
    return Outcome::NONE;
  }
  const bool better = state_.candidateAlarms <=
                      state_.activeAlarms + ALARM_ALLOWANCE;
  if (better) {
    state_.active = state_.candidate;
    state_.activeVersion = state_.candidateVersion;
  } else {
    ++state_.rejected;
  }
  state_.candidate = FACTORY;
  save();
  return better ? Outcome::PROMOTED : Outcome::REJECTED;
}

void ModelStore::fallBackToFactory(ModelPackage::Check why) {
  state_.active = FACTORY;
  state_.activeVersion = 1;
  state_.lastCheck = static_cast<uint8_t>(why);
  save();
}

void ModelStore::save() {
  storage_.saveRecord(KEY, &state_, sizeof(state_));
}
