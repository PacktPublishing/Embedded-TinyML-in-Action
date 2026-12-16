#pragma once

#include <stdint.h>

#include "report_codec.h"

// Decides, after every window, which frames the device should
// send. Alarms are reported when they start and when they
// clear; while an alarm lasts, a status follows at a fixed
// interval; and a heartbeat shows that the device is alive
// when nothing happens.
class EventReporter {
 public:
  struct Settings {
    uint32_t statusIntervalS = 30 * 60;
    uint32_t heartbeatIntervalS = 6 * 60 * 60;
  };

  struct Window {
    uint32_t timeS = 0;  // simulated seconds since start
    bool rangeConfirmed = false;
    bool autoencoderConfirmed = false;
    float tMeanC = 0.0f;
    float rhMeanPct = 0.0f;
    float scoreRatio = 0.0f;
  };

  explicit EventReporter(const Settings &s) : settings_(s) {}

  // Returns true and fills `frame` when this window needs a
  // frame. `confirmed` is true for frames that must be
  // acknowledged.
  bool update(const Window &w, ReportCodec::Event &frame,
              bool &confirmed);

  // Applies a command from the server. A new heartbeat
  // interval counts from the last frame sent.
  bool apply(const ReportCodec::Command &c);
  const Settings &settings() const { return settings_; }

 private:
  Settings settings_;
  bool alarm_ = false;
  uint8_t sequence_ = 0;
  uint32_t nextStatusS_ = 0;
  uint32_t nextHeartbeatS_ = 0;
  uint32_t lastFrameS_ = 0;
  bool started_ = false;
};
