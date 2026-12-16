#include "report_codec.h"

#include <math.h>

namespace ReportCodec {
namespace {

int32_t clampRound(float v, int32_t lo, int32_t hi) {
  const int32_t q = static_cast<int32_t>(lroundf(v));
  return q < lo ? lo : (q > hi ? hi : q);
}

void putI16(uint8_t *p, int32_t v) {
  p[0] = static_cast<uint8_t>((v >> 8) & 0xFF);
  p[1] = static_cast<uint8_t>(v & 0xFF);
}

int16_t getI16(const uint8_t *p) {
  return static_cast<int16_t>((p[0] << 8) | p[1]);
}

}  // namespace

size_t encodeEvent(const Event &e, uint8_t *out) {
  out[0] = static_cast<uint8_t>((e.type << 4) |
                                (e.flags & 0x0F));
  out[1] = e.sequence;
  putI16(out + 2, e.minutes);
  putI16(out + 4, clampRound(e.tMeanC * 100, -32768, 32767));
  out[6] = static_cast<uint8_t>(
      clampRound(e.rhMeanPct * 2, 0, 255));
  out[7] = static_cast<uint8_t>(
      clampRound(e.scoreRatio * 32, 0, 255));
  return EVENT_BYTES;
}

bool decodeEvent(const uint8_t *in, size_t length, Event &e) {
  if (length != EVENT_BYTES) return false;
  const uint8_t type = in[0] >> 4;
  if (type < ALARM_RAISED || type > STATUS) return false;
  e.type = static_cast<FrameType>(type);
  e.flags = in[0] & 0x0F;
  e.sequence = in[1];
  e.minutes = static_cast<uint16_t>(getI16(in + 2));
  e.tMeanC = getI16(in + 4) / 100.0f;
  e.rhMeanPct = in[6] / 2.0f;
  e.scoreRatio = in[7] / 32.0f;
  return true;
}

size_t encodeSummary(const Summary &s, uint8_t *out) {
  out[0] = static_cast<uint8_t>((SUMMARY << 4) |
                                (s.flags & 0x0F));
  out[1] = s.sequence;
  putI16(out + 2, s.minutes);
  putI16(out + 4, clampRound(s.tMinC * 100, -32768, 32767));
  putI16(out + 6, clampRound(s.tMeanC * 100, -32768, 32767));
  putI16(out + 8, clampRound(s.tMaxC * 100, -32768, 32767));
  out[10] = static_cast<uint8_t>(
      clampRound(s.rhMeanPct * 2, 0, 255));
  out[11] = static_cast<uint8_t>(
      clampRound(s.maxScoreRatio * 32, 0, 255));
  return SUMMARY_BYTES;
}

bool decodeSummary(const uint8_t *in, size_t length,
                   Summary &s) {
  if (length != SUMMARY_BYTES || (in[0] >> 4) != SUMMARY) {
    return false;
  }
  s.flags = in[0] & 0x0F;
  s.sequence = in[1];
  s.minutes = static_cast<uint16_t>(getI16(in + 2));
  s.tMinC = getI16(in + 4) / 100.0f;
  s.tMeanC = getI16(in + 6) / 100.0f;
  s.tMaxC = getI16(in + 8) / 100.0f;
  s.rhMeanPct = in[10] / 2.0f;
  s.maxScoreRatio = in[11] / 32.0f;
  return true;
}

bool decodeCommand(const uint8_t *in, size_t length,
                   Command &c) {
  if (length != 2 || in[1] == 0) return false;
  if (in[0] != SET_STATUS_MINUTES &&
      in[0] != SET_HEARTBEAT_HOURS) {
    return false;
  }
  c.type = static_cast<CommandType>(in[0]);
  c.value = in[1];
  return true;
}

size_t encodeFeatures(uint8_t sequence, const float *x,
                      uint8_t *out) {
  out[0] = static_cast<uint8_t>(FEATURES << 4);
  out[1] = sequence;
  for (int i = 0; i < 13; ++i) {
    putI16(out + 2 + 2 * i,
           clampRound(x[i] * 1000, -32768, 32767));
  }
  return FEATURE_BYTES;
}

}  // namespace ReportCodec
