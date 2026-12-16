#include "event_reporter.h"

using ReportCodec::Event;

bool EventReporter::update(const Window &w, Event &frame,
                           bool &confirmed) {
  if (!started_) {
    nextHeartbeatS_ = w.timeS + settings_.heartbeatIntervalS;
    started_ = true;
  }
  const bool alarm = w.rangeConfirmed || w.autoencoderConfirmed;
  confirmed = false;
  if (alarm != alarm_) {
    // A change of state: always reported, and acknowledged.
    frame.type = alarm ? ReportCodec::ALARM_RAISED
                       : ReportCodec::ALARM_CLEARED;
    confirmed = true;
    nextStatusS_ = w.timeS + settings_.statusIntervalS;
  } else if (alarm && w.timeS >= nextStatusS_) {
    frame.type = ReportCodec::STATUS;  // alarm still active
    nextStatusS_ += settings_.statusIntervalS;
  } else if (w.timeS >= nextHeartbeatS_) {
    frame.type = ReportCodec::STATUS;  // nothing to report
  } else {
    return false;
  }
  alarm_ = alarm;
  nextHeartbeatS_ = w.timeS + settings_.heartbeatIntervalS;
  uint8_t flags = alarm ? ReportCodec::ALARM_ACTIVE : 0;
  if (w.rangeConfirmed) flags |= ReportCodec::RANGE;
  if (w.autoencoderConfirmed) flags |= ReportCodec::AUTOENCODER;
  frame.flags = flags;
  frame.sequence = sequence_++;
  frame.minutes = static_cast<uint16_t>(w.timeS / 60);
  frame.tMeanC = w.tMeanC;
  frame.rhMeanPct = w.rhMeanPct;
  frame.scoreRatio = w.scoreRatio;
  return true;
}
