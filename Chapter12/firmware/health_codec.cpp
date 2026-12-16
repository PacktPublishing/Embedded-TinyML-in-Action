#include "health_codec.h"

#include <math.h>

namespace HealthCodec {
namespace {

int32_t clampRound(float v, int32_t lo, int32_t hi) {
  const int32_t r = static_cast<int32_t>(lroundf(v));
  return r < lo ? lo : (r > hi ? hi : r);
}

void putU16(uint8_t *p, uint16_t v) {
  p[0] = static_cast<uint8_t>(v >> 8);
  p[1] = static_cast<uint8_t>(v & 0xFF);
}

uint16_t getU16(const uint8_t *p) {
  return static_cast<uint16_t>((p[0] << 8) | p[1]);
}

}  // namespace

size_t encodeHealth(const Health &h, uint8_t *out) {
  out[0] = static_cast<uint8_t>((HEALTH << 4) |
                                static_cast<uint8_t>(h.state));
  out[1] = h.sequence;
  putU16(out + 2, h.minutes);
  out[4] = h.reasons;
  putU16(out + 5, h.modelVersion);
  out[7] = static_cast<uint8_t>(
      (h.lastCheck << 4) | (h.rejected > 15 ? 15 : h.rejected));
  out[8] = h.resets;
  out[9] = h.alarmsThisWeek;
  putU16(out + 10, static_cast<uint16_t>(clampRound(
                       h.aeThreshold * 10000.0f, 0, 65535)));
  return HEALTH_BYTES;
}

bool decodeHealth(const uint8_t *in, size_t length, Health &h) {
  if (length != HEALTH_BYTES || (in[0] >> 4) != HEALTH) {
    return false;
  }
  h.state = static_cast<State>(in[0] & 0x3);
  h.sequence = in[1];
  h.minutes = getU16(in + 2);
  h.reasons = in[4];
  h.modelVersion = getU16(in + 5);
  h.lastCheck = in[7] >> 4;
  h.rejected = in[7] & 0xF;
  h.resets = in[8];
  h.alarmsThisWeek = in[9];
  h.aeThreshold = getU16(in + 10) / 10000.0f;
  return true;
}

size_t encodeSettings(const DetectionSettings &s,
                      uint8_t *out) {
  out[0] = SET_SETTINGS;
  putU16(out + 1, static_cast<uint16_t>(clampRound(
                      s.aeThreshold * 10000.0f, 1, 65535)));
  putU16(out + 3, static_cast<uint16_t>(
                      clampRound(s.tMin * 10.0f, 0, 65535)));
  putU16(out + 5, static_cast<uint16_t>(
                      clampRound(s.tMax * 10.0f, 0, 65535)));
  out[7] = static_cast<uint8_t>(clampRound(s.rhMin, 0, 100));
  out[8] = static_cast<uint8_t>(clampRound(s.rhMax, 0, 100));
  return SETTINGS_BYTES;
}

bool decodeSettings(const uint8_t *in, size_t length,
                    DetectionSettings &s) {
  if (length != SETTINGS_BYTES || in[0] != SET_SETTINGS) {
    return false;
  }
  s.aeThreshold = getU16(in + 1) / 10000.0f;
  s.tMin = getU16(in + 3) / 10.0f;
  s.tMax = getU16(in + 5) / 10.0f;
  s.rhMin = in[7];
  s.rhMax = in[8];
  return true;
}

}  // namespace HealthCodec
