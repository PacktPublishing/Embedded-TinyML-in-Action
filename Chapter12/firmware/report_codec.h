#pragma once

#include <stddef.h>
#include <stdint.h>

// Binary frames sent by the greenhouse monitor. Every value is
// scaled to an integer, so an alarm fits in 8 bytes instead of
// the 100 or more that the same fields take as JSON text.
namespace ReportCodec {

enum FrameType : uint8_t {
  ALARM_RAISED = 0x1,
  ALARM_CLEARED = 0x2,
  STATUS = 0x3,
  SUMMARY = 0x4,
  FEATURES = 0x5,
};

// Which detectors were confirmed when the frame was built.
enum Flags : uint8_t {
  RANGE = 0x1,
  AUTOENCODER = 0x2,
  ALARM_ACTIVE = 0x4,
};

constexpr size_t EVENT_BYTES = 8;
constexpr size_t SUMMARY_BYTES = 12;
constexpr size_t FEATURE_BYTES = 28;

struct Event {
  FrameType type = STATUS;
  uint8_t flags = 0;
  uint8_t sequence = 0;
  uint16_t minutes = 0;  // since start; wraps after 45 days
  float tMeanC = 0.0f;   // sent in 0.01 C steps
  float rhMeanPct = 0.0f;  // sent in 0.5 % steps
  float scoreRatio = 0.0f;  // autoencoder score / threshold,
                            // sent in 1/32 steps up to 7.9
};

struct Summary {
  uint8_t sequence = 0;
  uint8_t flags = 0;  // any confirmed detector in the period
  uint16_t minutes = 0;
  float tMinC = 0.0f, tMeanC = 0.0f, tMaxC = 0.0f;
  float rhMeanPct = 0.0f;
  float maxScoreRatio = 0.0f;
};

size_t encodeEvent(const Event &e, uint8_t *out);
bool decodeEvent(const uint8_t *in, size_t length, Event &e);
size_t encodeSummary(const Summary &s, uint8_t *out);
bool decodeSummary(const uint8_t *in, size_t length,
                   Summary &s);
// Commands sent down from the server, two bytes each.
enum CommandType : uint8_t {
  SET_STATUS_MINUTES = 0x10,   // status interval during alarms
  SET_HEARTBEAT_HOURS = 0x11,  // heartbeat interval
};
struct Command {
  CommandType type = SET_HEARTBEAT_HOURS;
  uint8_t value = 0;
};
bool decodeCommand(const uint8_t *in, size_t length,
                   Command &c);

// 13 standardised features in 1/1000 steps, for streaming.
size_t encodeFeatures(uint8_t sequence, const float *x,
                      uint8_t *out);

}  // namespace ReportCodec
