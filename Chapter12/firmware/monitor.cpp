#include "monitor.h"

#include <Arduino.h>
#include <math.h>
#include <string.h>

#include <new>

#include "detector_params.h"
#include "model_data.h"
#include "report_codec.h"

namespace {

using ModelPackage::Check;

// RAM copies of the model in charge and of a candidate.
alignas(16) uint8_t activeBytes[ModelPackage::MAX_MODEL_BYTES];
alignas(16) uint8_t shadowBytes[ModelPackage::MAX_MODEL_BYTES];

// Failed reads in a row before the sensor counts as failed:
// 20 samples, 10 minutes.
constexpr uint16_t SENSOR_FAILED_READS = 20;
constexpr uint32_t POLL_RETRY_MS = 60000;

// The factory model and its settings, as Chapter 5 deployed it.
ModelPackage::Manifest factoryManifest() {
  ModelPackage::Manifest m;
  m.version = 1;
  m.modelLength = ModelData::AUTOENCODER_INT8_LEN;
  m.settings = factorySettings();
  m.inputScale = ModelData::INPUT_SCALE;
  m.inputZeroPoint = ModelData::INPUT_ZERO_POINT;
  m.outputScale = ModelData::OUTPUT_SCALE;
  m.outputZeroPoint = ModelData::OUTPUT_ZERO_POINT;
  for (size_t i = 0; i < ModelPackage::FEATURES; ++i) {
    m.featureMean[i] = DetectorParams::FEATURE_MEAN[i];
    m.featureScale[i] = DetectorParams::FEATURE_SCALE[i];
  }
  return m;
}

struct SavedSettings {
  uint16_t version;
  uint8_t learned;
  DetectionSettings settings;
  uint16_t windowsThisWeek;
};

}  // namespace

Monitor::Monitor(Storage &storage, VirtualLoRaLink &link,
                 uint8_t *arena, uint8_t *shadowArena,
                 size_t arenaBytes, const Options &options)
    : storage_(storage),
      link_(link),
      store_(storage),
      reporter_(EventReporter::Settings{}),
      options_(options),
      arena_(arena),
      shadowArena_(shadowArena),
      arenaBytes_(arenaBytes) {}

uint16_t Monitor::modelVersion() const {
  return active_.ready ? active_.manifest.version : 0;
}

HealthCodec::State Monitor::state() const {
  if (sensorFailed_) return HealthCodec::State::SAFE;
  if (!active_.ready) return HealthCodec::State::DEGRADED;
  return HealthCodec::State::NORMAL;
}

uint8_t Monitor::reasons() const {
  uint8_t r = 0;
  if (sensorFailed_) r |= HealthCodec::SENSOR_FAILED;
  if (!active_.ready) r |= HealthCodec::MODEL_UNAVAILABLE;
  if (factoryFallback_) r |= HealthCodec::FACTORY_FALLBACK;
  if (shadow_.ready) r |= HealthCodec::SHADOW;
  if (store_.receiving()) r |= HealthCodec::RECEIVING;
  if (recalibrated_) r |= HealthCodec::RECALIBRATED;
  return r;
}

void Monitor::log(uint32_t nowMs, const char *what) {
  const uint32_t minutes = nowMs / 60000 + options_.startMinute;
  Serial.printf("d%lu %02lu:%02lu %s\n",
                static_cast<unsigned long>(minutes / 1440),
                static_cast<unsigned long>(minutes / 60 % 24),
                static_cast<unsigned long>(minutes % 60), what);
}

// -------------------------------------------------------
// models

bool Monitor::startModel(Runner &r, uint8_t slot,
                         uint8_t *arena, uint8_t *buffer,
                         Check &why) {
  r.ready = false;
  r.range = Confirmation(2);
  r.ae = Confirmation(2);
  r.alarm = false;
  const unsigned char *bytes = ModelData::AUTOENCODER_INT8;
  if (slot == ModelStore::FACTORY) {
    r.manifest = factoryManifest();
  } else {
    why = store_.load(slot, r.manifest, buffer,
                      ModelPackage::MAX_MODEL_BYTES);
    if (why != Check::OK) return false;
    bytes = buffer;
  }
  r.settings = r.manifest.settings;
  const ModelSpec spec = {
      "greenhouse",           bytes,
      r.manifest.modelLength, true,
      r.manifest.inputScale,  r.manifest.inputZeroPoint,
      r.manifest.outputScale, r.manifest.outputZeroPoint};
  // A fresh runner each time: the old interpreter is released.
  r.model.~AutoencoderRunner();
  new (&r.model) AutoencoderRunner();
  const size_t size = arenaLimit_ && arenaLimit_ < arenaBytes_
                          ? arenaLimit_
                          : arenaBytes_;
  if (!r.model.begin(spec, arena, size)) {
    why = Check::LOAD;
    return false;
  }
  r.ready = true;
  if (slot != ModelStore::FACTORY && !parityOk(r)) {
    r.ready = false;
    why = Check::PARITY;
    return false;
  }
  why = Check::OK;
  return true;
}

bool Monitor::parityOk(Runner &r) {
  float x[ModelPackage::FEATURES];
  for (size_t i = 0; i < ModelPackage::FEATURES; ++i) {
    x[i] = (r.manifest.parityInput[i] -
            r.manifest.featureMean[i]) /
           r.manifest.featureScale[i];
  }
  const ScoreResult s = r.model.score(x);
  return s.valid && fabsf(s.score - r.manifest.parityScore) <=
                        r.manifest.parityTolerance;
}

bool Monitor::decide(Runner &r, const FeatureVector &f,
                     float &score, bool &failed, bool &rangeOk,
                     bool &aeOk) {
  const DetectionSettings &s =
      &r == &active_ ? settings_ : r.settings;
  const float t = f.values[T_MEAN], rh = f.values[RH_MEAN];
  const bool range =
      t < s.tMin || t > s.tMax || rh < s.rhMin || rh > s.rhMax;
  bool flagged = false;
  failed = false;
  score = 0.0f;
  if (r.ready) {
    float x[FeatureVector::SIZE];
    for (size_t i = 0; i < FeatureVector::SIZE; ++i) {
      x[i] = (f.values[i] - r.manifest.featureMean[i]) /
             r.manifest.featureScale[i];
    }
    const ScoreResult result = r.model.score(x);
    failed = !result.valid;
    score = result.score;
    flagged = result.valid && result.score > s.aeThreshold;
  }
  rangeOk = r.range.update(range);
  aeOk = r.ae.update(flagged);
  const bool alarm = rangeOk || aeOk;
  const bool raised = alarm && !r.alarm;
  r.alarm = alarm;
  return raised;
}

// --------------------------------------------------------
// start

void Monitor::begin() {
  const bool dropped = store_.begin();
  const ModelStore::State &st = store_.state();
  Check why = Check::OK;
  char line[96];

  if (st.active != ModelStore::FACTORY &&
      !startModel(active_, st.active, arena_, activeBytes,
                  why)) {
    snprintf(line, sizeof(line),
             "BOOT: model v%u failed its %s check, factory "
             "model instead",
             st.activeVersion, ModelPackage::checkName(why));
    log(0, line);
    store_.fallBackToFactory(why);
    factoryFallback_ = true;
  }
  if (!active_.ready &&
      !startModel(active_, ModelStore::FACTORY, arena_, nullptr,
                  why)) {
    log(0, "BOOT: no model can run, range threshold only");
  }
  if (dropped) {
    log(0, "BOOT: candidate dropped after repeated resets");
  }
  if (st.candidate != ModelStore::FACTORY) {
    if (startModel(shadow_, st.candidate, shadowArena_,
                   shadowBytes, why)) {
      log(0, "BOOT: candidate model back in shadow");
    } else {
      store_.refuse(why);
    }
  }

  // Settings: learned or received ones for this model, if any.
  settings_ =
      active_.ready ? active_.settings : factorySettings();
  SavedSettings saved;
  if (storage_.loadRecord("settings", &saved, sizeof(saved)) &&
      saved.version == st.activeVersion) {
    settings_ = clampToEnvelope(saved.settings);
    recalibrated_ = saved.learned;
    windowsThisWeek_ = saved.windowsThisWeek;
  }
  storage_.loadRecord("calib", calibrator_.data(),
                      ThresholdCalibrator::dataSize());

  snprintf(line, sizeof(line),
           "BOOT %u: model v%u, %s, threshold %.4f, "
           "range %.1f to %.1f C",
           st.resets, st.activeVersion,
           state() == HealthCodec::State::NORMAL ? "NORMAL"
                                                 : "DEGRADED",
           settings_.aeThreshold, settings_.tMin,
           settings_.tMax);
  log(0, line);
  sendHealth(0, true);
}

// ------------------------------------------------------
// samples

void Monitor::onSample(const ClimateSample &raw,
                       float hourOfDay, uint32_t nowMs) {
  // The sensor: failed reads in a row.
  const bool failedRead =
      isnan(raw.temperatureC) || isnan(raw.humidityPct);
  failedReads_ = failedRead ? failedReads_ + 1 : 0;
  const bool failedNow = failedReads_ >= SENSOR_FAILED_READS;
  if (failedNow != sensorFailed_) {
    sensorFailed_ = failedNow;
    log(nowMs, failedNow ? "SENSOR FAILED: state SAFE, "
                           "detection paused"
                         : "SENSOR BACK: detection resumed");
    sendHealth(nowMs, true);
  }

  queue_.service(link_, nowMs);
  handleDownlinks(nowMs);

  const CleanSample clean =
      cleaner_.clean(raw.temperatureC, raw.humidityPct);
  if (!cleaner_.hasReference()) return;
  if (!extractor_.push(clean)) return;
  FeatureVector f;
  extractor_.features(hourOfDay, f);
  onWindow(f, nowMs);
}

void Monitor::onWindow(const FeatureVector &f, uint32_t nowMs) {
  char line[96];
  EventReporter::Window w;
  w.timeS = nowMs / 1000;
  w.tMeanC = f.values[T_MEAN];
  w.rhMeanPct = f.values[RH_MEAN];

  if (sensorFailed_) {
    // The readings are stale: keep the alarm as it was.
    w.rangeConfirmed = alarm_;
  } else {
    float score = 0.0f;
    bool failed = false, rangeOk = false, aeOk = false;
    const bool raised =
        decide(active_, f, score, failed, rangeOk, aeOk);
    if (failed) {
      log(nowMs, "MODEL FAILED: range threshold only");
      active_.ready = false;
      sendHealth(nowMs, true);
    }
    w.rangeConfirmed = rangeOk;
    w.autoencoderConfirmed = aeOk;
    w.scoreRatio = score / settings_.aeThreshold;
    if (raised) {
      ++alarmsRaised_;
      if (alarmsThisWeek_ < 0xFF) ++alarmsThisWeek_;
    }
    if (active_.ready && options_.recalibrate) {
      calibrator_.add(score, w.tMeanC, w.rhMeanPct);
    }

    // A candidate model on trial decides nothing yet.
    if (shadow_.ready) {
      float s2;
      bool f2, r2, a2;
      const bool raised2 = decide(shadow_, f, s2, f2, r2, a2);
      const ModelStore::Outcome o =
          store_.shadowWindow(raised, raised2, f2);
      const uint16_t v = shadow_.manifest.version;
      if (o == ModelStore::Outcome::PROMOTED) {
        Check why;
        startModel(active_, store_.state().active, arena_,
                   activeBytes, why);
        settings_ = active_.settings;
        recalibrated_ = false;
        factoryFallback_ = false;
        windowsThisWeek_ = 0;
        calibrator_.clear();
        shadow_.ready = false;
        snprintf(line, sizeof(line),
                 "PROMOTED: model v%u in charge after 24 h in "
                 "shadow (alarms %u, old model %u)",
                 v, store_.state().candidateAlarms,
                 store_.state().activeAlarms);
        log(nowMs, line);
        sendHealth(nowMs, true);
      } else if (o == ModelStore::Outcome::REJECTED) {
        shadow_.ready = false;
        snprintf(
            line, sizeof(line),
            "REJECTED: model v%u (alarms %u, old model %u)", v,
            store_.state().candidateAlarms,
            store_.state().activeAlarms);
        log(nowMs, line);
        sendHealth(nowMs, true);
      }
    }
  }
  alarm_ = w.rangeConfirmed || w.autoencoderConfirmed;

  ReportCodec::Event frame;
  bool confirmed = false;
  if (reporter_.update(w, frame, confirmed)) {
    if (frame.type == ReportCodec::STATUS && !alarm_) {
      // A heartbeat: the health frame says more.
      sendHealth(nowMs, false);
    } else {
      uint8_t payload[ReportCodec::EVENT_BYTES];
      const size_t n = ReportCodec::encodeEvent(frame, payload);
      log(nowMs, frame.type == ReportCodec::ALARM_RAISED
                     ? "ALARM RAISED"
                 : frame.type == ReportCodec::ALARM_CLEARED
                     ? "ALARM CLEARED"
                     : "STATUS");
      send(payload, n, confirmed, nowMs);
    }
  }

  if (++windowsThisWeek_ % 288 == 0) saveCalibration();
  if (windowsThisWeek_ >= options_.windowsPerWeek)
    endWeek(nowMs);
}

void Monitor::endWeek(uint32_t nowMs) {
  windowsThisWeek_ = 0;
  alarmsThisWeek_ = 0;
  DetectionSettings s;
  if (options_.recalibrate && calibrator_.endWeek(s)) {
    settings_ = s;
    recalibrated_ = true;
    char line[96];
    snprintf(line, sizeof(line),
             "RECALIBRATED: threshold %.4f, %.1f to %.1f C, "
             "%.0f to %.0f %%RH",
             s.aeThreshold, s.tMin, s.tMax, s.rhMin, s.rhMax);
    log(nowMs, line);
  }
  saveCalibration();
}

void Monitor::saveCalibration() {
  SavedSettings saved{store_.state().activeVersion,
                      static_cast<uint8_t>(recalibrated_),
                      settings_, windowsThisWeek_};
  storage_.saveRecord("settings", &saved, sizeof(saved));
  storage_.saveRecord("calib", calibrator_.data(),
                      ThresholdCalibrator::dataSize());
}

// ----------------------------------------------------
// downlinks

void Monitor::handleDownlinks(uint32_t nowMs) {
  uint8_t data[VirtualLoRaLink::MAX_DOWNLINK];
  const size_t n = link_.receive(data, sizeof(data));
  if (n > 0) {
    pollPending_ = false;
    handleCommand(data, n, nowMs);
  }
  // More downlinks wait at the server: send a one-byte poll to
  // open another receive window. If a poll goes unanswered (the
  // gateway is waiting out its own duty cycle), try again a
  // minute later.
  if (link_.downlinksWaiting() > 0 && queue_.size() == 0 &&
      (!pollPending_ || nowMs - lastPollMs_ >= POLL_RETRY_MS)) {
    const uint8_t poll = HealthCodec::POLL << 4;
    queue_.push(&poll, 1, false);
    pollPending_ = true;
    lastPollMs_ = nowMs;
  }
}

void Monitor::handleCommand(const uint8_t *data, size_t length,
                            uint32_t nowMs) {
  char line[96];
  ReportCodec::Command c;
  DetectionSettings s;
  if (ReportCodec::decodeCommand(data, length, c)) {
    reporter_.apply(c);
    log(nowMs, "COMMAND: reporting intervals changed");
  } else if (HealthCodec::decodeSettings(data, length, s)) {
    settings_ = clampToEnvelope(s);
    recalibrated_ = false;
    saveCalibration();
    snprintf(line, sizeof(line),
             "SETTINGS: threshold %.4f, %.1f to %.1f C, "
             "%.0f to %.0f %%RH",
             settings_.aeThreshold, settings_.tMin,
             settings_.tMax, settings_.rhMin, settings_.rhMax);
    log(nowMs, line);
  } else if (data[0] == HealthCodec::UPDATE_BEGIN &&
             length == HealthCodec::BEGIN_BYTES) {
    const uint16_t version =
        static_cast<uint16_t>((data[1] << 8) | data[2]);
    const uint16_t bytes =
        static_cast<uint16_t>((data[3] << 8) | data[4]);
    const uint32_t crc =
        (static_cast<uint32_t>(data[5]) << 24) |
        (static_cast<uint32_t>(data[6]) << 16) |
        (static_cast<uint32_t>(data[7]) << 8) | data[8];
    shadow_.ready = false;
    if (store_.beginUpdate(version, bytes, crc)) {
      snprintf(line, sizeof(line),
               "UPDATE: model v%u, %u B in %u fragments",
               version, bytes,
               static_cast<unsigned>(
                   (bytes + ModelStore::FRAGMENT_BYTES - 1) /
                   ModelStore::FRAGMENT_BYTES));
      log(nowMs, line);
    } else {
      store_.refuse(Check::MANIFEST);
      log(nowMs, "UPDATE REFUSED: package too large");
      sendHealth(nowMs, true);
    }
  } else if (data[0] == HealthCodec::UPDATE_FRAGMENT &&
             length >= 3) {
    if (store_.addFragment(data[1], data + 2, length - 2) &&
        store_.complete()) {
      finishUpdate(nowMs);
    }
  }
}

void Monitor::finishUpdate(uint32_t nowMs) {
  char line[96];
  ModelPackage::Manifest m;
  Check why = store_.checkPackage(m);
  if (why == Check::OK) {
    startModel(shadow_, store_.targetSlot(), shadowArena_,
               shadowBytes, why);
  }
  if (why == Check::OK) {
    store_.startShadow();
    snprintf(line, sizeof(line),
             "UPDATE COMPLETE: model v%u passed its checks, in "
             "shadow for 24 h",
             m.version);
  } else {
    store_.refuse(why);
    shadow_.ready = false;
    snprintf(line, sizeof(line),
             "UPDATE REFUSED: %s check failed, model v%u kept",
             ModelPackage::checkName(why),
             store_.state().activeVersion);
  }
  log(nowMs, line);
  sendHealth(nowMs, true);
}

// ------------------------------------------------------
// uplinks

void Monitor::sendHealth(uint32_t nowMs, bool confirmed) {
  HealthCodec::Health h;
  h.state = state();
  h.reasons = reasons();
  h.sequence = healthSequence_++;
  h.minutes = static_cast<uint16_t>(nowMs / 60000);
  h.modelVersion = store_.state().activeVersion;
  h.lastCheck = store_.state().lastCheck;
  h.rejected = store_.state().rejected;
  h.resets = store_.state().resets;
  h.alarmsThisWeek = alarmsThisWeek_;
  h.aeThreshold = settings_.aeThreshold;
  uint8_t payload[HealthCodec::HEALTH_BYTES];
  const size_t n = HealthCodec::encodeHealth(h, payload);
  send(payload, n, confirmed, nowMs);
}

void Monitor::send(const uint8_t *data, size_t length,
                   bool confirmed, uint32_t nowMs) {
  queue_.push(data, length, confirmed);
  ++framesSent_;
  queue_.service(link_, nowMs);
}
