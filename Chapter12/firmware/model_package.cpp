#include "model_package.h"

#include <string.h>

uint32_t crc32(const uint8_t *data, size_t length) {
  uint32_t crc = 0xFFFFFFFFu;
  for (size_t i = 0; i < length; ++i) {
    crc ^= data[i];
    for (int b = 0; b < 8; ++b) {
      crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
  }
  return ~crc;
}

namespace ModelPackage {
namespace {

// Little-endian writers and readers, so the layout does not
// depend on the compiler.
struct Writer {
  uint8_t *p;
  void u8(uint8_t v) { *p++ = v; }
  void u16(uint16_t v) {
    u8(v & 0xFF);
    u8(v >> 8);
  }
  void u32(uint32_t v) {
    u16(v & 0xFFFF);
    u16(v >> 16);
  }
  void f32(float v) {
    uint32_t u;
    memcpy(&u, &v, 4);
    u32(u);
  }
};

struct Reader {
  const uint8_t *p;
  uint8_t u8() { return *p++; }
  uint16_t u16() {
    const uint16_t lo = u8();
    return static_cast<uint16_t>(lo | (u8() << 8));
  }
  uint32_t u32() {
    const uint32_t lo = u16();
    return lo | (static_cast<uint32_t>(u16()) << 16);
  }
  float f32() {
    const uint32_t u = u32();
    float v;
    memcpy(&v, &u, 4);
    return v;
  }
};

}  // namespace

const char *checkName(Check c) {
  switch (c) {
    case Check::OK:
      return "ok";
    case Check::INCOMPLETE:
      return "incomplete";
    case Check::PACKAGE_CRC:
      return "package CRC";
    case Check::MANIFEST:
      return "manifest";
    case Check::MODEL_CRC:
      return "model CRC";
    case Check::ENVELOPE:
      return "safety envelope";
    case Check::LOAD:
      return "model load";
    case Check::PARITY:
      return "parity";
  }
  return "?";
}

size_t encodeManifest(const Manifest &m, uint8_t *out) {
  Writer w{out};
  w.u32(MAGIC);
  w.u16(m.version);
  w.u16(m.modelLength);
  w.u32(m.modelCrc);
  const DetectionSettings &s = m.settings;
  w.f32(s.aeThreshold);
  w.f32(s.tMin);
  w.f32(s.tMax);
  w.f32(s.rhMin);
  w.f32(s.rhMax);
  w.f32(m.inputScale);
  w.u32(static_cast<uint32_t>(m.inputZeroPoint));
  w.f32(m.outputScale);
  w.u32(static_cast<uint32_t>(m.outputZeroPoint));
  for (float v : m.featureMean) w.f32(v);
  for (float v : m.featureScale) w.f32(v);
  for (float v : m.parityInput) w.f32(v);
  w.f32(m.parityScore);
  w.f32(m.parityTolerance);
  w.u32(0);  // reserved
  w.u32(0);
  w.u32(crc32(out, static_cast<size_t>(w.p - out)));
  return static_cast<size_t>(w.p - out);
}

Check decodeManifest(const uint8_t *in, size_t length,
                     Manifest &m) {
  if (length < MANIFEST_BYTES) return Check::MANIFEST;
  Reader r{in};
  if (r.u32() != MAGIC) return Check::MANIFEST;
  const uint32_t expected = crc32(in, MANIFEST_BYTES - 4);
  m.version = r.u16();
  m.modelLength = r.u16();
  m.modelCrc = r.u32();
  DetectionSettings &s = m.settings;
  s.aeThreshold = r.f32();
  s.tMin = r.f32();
  s.tMax = r.f32();
  s.rhMin = r.f32();
  s.rhMax = r.f32();
  m.inputScale = r.f32();
  m.inputZeroPoint = static_cast<int32_t>(r.u32());
  m.outputScale = r.f32();
  m.outputZeroPoint = static_cast<int32_t>(r.u32());
  for (float &v : m.featureMean) v = r.f32();
  for (float &v : m.featureScale) v = r.f32();
  for (float &v : m.parityInput) v = r.f32();
  m.parityScore = r.f32();
  m.parityTolerance = r.f32();
  r.u32();  // reserved
  r.u32();
  if (r.u32() != expected) return Check::MANIFEST;
  if (m.modelLength == 0 || m.modelLength > MAX_MODEL_BYTES ||
      MANIFEST_BYTES + m.modelLength > length) {
    return Check::MANIFEST;
  }
  return Check::OK;
}

}  // namespace ModelPackage
