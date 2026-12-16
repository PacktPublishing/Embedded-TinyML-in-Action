#pragma once

#include <stddef.h>
#include <stdint.h>

#include "model_package.h"
#include "persistent_storage.h"

// Keeps track of which model the device runs, receives new
// models into the slot that is not in use, and decides when a
// new model may take over. The factory model is compiled into
// the firmware and is always there to fall back to.
class ModelStore {
 public:
  static constexpr uint8_t FACTORY = 0xFF;
  static constexpr uint8_t MAX_FRAGMENTS = 82;  // 8192 B
  static constexpr size_t FRAGMENT_BYTES = 100;
  // A candidate model runs in shadow for one day, beside the
  // model in charge, before it may take over.
  static constexpr uint16_t SHADOW_WINDOWS = 288;
  // It takes over only if it raised no more alarms than the
  // current model, plus this allowance.
  static constexpr uint8_t ALARM_ALLOWANCE = 1;
  // A candidate present at this many boots in a row is dropped:
  // it may be what keeps resetting the device.
  static constexpr uint8_t MAX_PENDING_BOOTS = 2;

  // Persisted in NVS after every change.
  struct State {
    uint8_t active = FACTORY;
    uint8_t candidate = FACTORY;  // FACTORY when there is none
    uint16_t activeVersion = 1;
    uint16_t candidateVersion = 0;
    uint16_t shadowLeft = 0;
    uint8_t activeAlarms = 0;  // during the shadow period
    uint8_t candidateAlarms = 0;
    uint8_t pendingBoots = 0;
    uint8_t lastCheck = 0;  // ModelPackage::Check
    uint8_t rejected = 0;   // candidates refused or dropped
    uint8_t resets = 0;
  };

  enum class Outcome : uint8_t { NONE, PROMOTED, REJECTED };

  explicit ModelStore(Storage &storage) : storage_(storage) {}

  // Loads the state and counts the boot. Returns true if a
  // candidate was dropped because of repeated resets.
  bool begin();

  // Receiving an update.
  bool beginUpdate(uint16_t version, uint16_t length,
                   uint32_t crc);
  bool addFragment(uint8_t index, const uint8_t *data,
                   size_t length);
  bool receiving() const { return receiving_; }
  bool complete() const;
  uint8_t missing() const;
  // Checks a complete package: CRCs, manifest, envelope. The
  // caller then loads the model and runs the parity check.
  ModelPackage::Check checkPackage(ModelPackage::Manifest &m);
  // Makes the received package the candidate.
  void startShadow();
  // The checks the caller ran failed: drop the package.
  void refuse(ModelPackage::Check why);

  // Reads a slot's manifest and model into RAM.
  ModelPackage::Check load(uint8_t slot,
                           ModelPackage::Manifest &m,
                           uint8_t *model, size_t capacity);

  // Called after every window while a candidate is in shadow.
  Outcome shadowWindow(bool activeRaised, bool candidateRaised,
                       bool candidateFailed);
  // The model in charge cannot run: fall back to the factory
  // model.
  void fallBackToFactory(ModelPackage::Check why);

  const State &state() const { return state_; }
  uint8_t targetSlot() const;

 private:
  void save();
  Storage &storage_;
  State state_{};
  bool receiving_ = false;
  uint16_t version_ = 0;
  uint16_t length_ = 0;
  uint32_t crc_ = 0;
  uint8_t received_[(MAX_FRAGMENTS + 7) / 8] =
      {};  // a bit each
};
