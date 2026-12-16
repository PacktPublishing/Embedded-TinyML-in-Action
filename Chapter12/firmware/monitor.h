#pragma once

#include <stddef.h>
#include <stdint.h>

#include "autoencoder_runner.h"
#include "detection_settings.h"
#include "detectors.h"
#include "event_reporter.h"
#include "greenhouse_sim.h"
#include "health_codec.h"
#include "model_package.h"
#include "model_store.h"
#include "persistent_storage.h"
#include "radio_link.h"
#include "sample_cleaner.h"
#include "threshold_calibrator.h"
#include "uplink_queue.h"
#include "window_features.h"

// The whole greenhouse monitor of Chapters 4, 5 and 11, made
// resilient. It degrades instead of failing: if a model cannot
// run, the range threshold carries on alone; if the sensor
// fails, it says so instead of reporting false alarms. It
// recalibrates itself each week, accepts new settings and new
// models from the server, tries a new model in shadow before
// trusting it, and reports its own health.
class Monitor {
 public:
  struct Options {
    bool recalibrate = true;  // weekly on-device recalibration
    uint16_t windowsPerWeek = 7 * 288;
    uint32_t startMinute = 0;  // time of day at start, for logs
  };

  Monitor(Storage &storage, VirtualLoRaLink &link,
          uint8_t *arena, uint8_t *shadowArena,
          size_t arenaBytes, const Options &options);

  // Restores the saved state and starts the best model that
  // passes its checks.
  void begin();

  // One sensor sample (every 30 simulated seconds).
  void onSample(const ClimateSample &raw, float hourOfDay,
                uint32_t nowMs);

  HealthCodec::State state() const;
  uint8_t reasons() const;
  const DetectionSettings &settings() const {
    return settings_;
  }
  const ModelStore &store() const { return store_; }
  bool alarmActive() const { return alarm_; }
  uint32_t alarmsRaised() const { return alarmsRaised_; }
  uint32_t framesSent() const { return framesSent_; }
  uint16_t modelVersion() const;

  // Desktop tests only: make the tensor arena too small, as a
  // firmware change that grows the model's needs would.
  void limitArena(size_t bytes) { arenaLimit_ = bytes; }

 private:
  struct Runner {
    AutoencoderRunner model;
    ModelPackage::Manifest manifest{};
    DetectionSettings settings{};
    Confirmation range{2}, ae{2};
    bool ready = false;
    bool alarm = false;
  };

  bool startModel(Runner &r, uint8_t slot, uint8_t *arena,
                  uint8_t *buffer, ModelPackage::Check &why);
  bool parityOk(Runner &r);
  // Scores a window with one model; returns true if flagged by
  // either detector after confirmation, and whether it ran.
  bool decide(Runner &r, const FeatureVector &f, float &score,
              bool &failed, bool &rangeOk, bool &aeOk);
  void onWindow(const FeatureVector &f, uint32_t nowMs);
  void handleDownlinks(uint32_t nowMs);
  void handleCommand(const uint8_t *data, size_t length,
                     uint32_t nowMs);
  void finishUpdate(uint32_t nowMs);
  void endWeek(uint32_t nowMs);
  void sendHealth(uint32_t nowMs, bool confirmed);
  void send(const uint8_t *data, size_t length, bool confirmed,
            uint32_t nowMs);
  void log(uint32_t nowMs, const char *what);
  void saveCalibration();

  Storage &storage_;
  VirtualLoRaLink &link_;
  ModelStore store_;
  ThresholdCalibrator calibrator_;
  SampleCleaner cleaner_;
  WindowFeatureExtractor extractor_;
  EventReporter reporter_;
  UplinkQueue queue_;
  Options options_;
  uint8_t *arena_;
  uint8_t *shadowArena_;
  size_t arenaBytes_;
  size_t arenaLimit_ = 0;
  Runner active_;
  Runner shadow_;
  DetectionSettings settings_{};
  bool recalibrated_ = false;
  bool factoryFallback_ = false;
  uint16_t failedReads_ = 0;
  bool sensorFailed_ = false;
  bool alarm_ = false;
  uint8_t healthSequence_ = 0;
  uint16_t windowsThisWeek_ = 0;
  uint8_t alarmsThisWeek_ = 0;
  uint32_t alarmsRaised_ = 0;
  uint32_t framesSent_ = 0;
  bool pollPending_ = false;
  uint32_t lastPollMs_ = 0;
};
