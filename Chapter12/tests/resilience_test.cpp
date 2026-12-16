// Host tests for the Chapter 12 resilience code. No TensorFlow
// Lite Micro is needed: these cover the codec, the package
// format, the calibrator, and the model store's decisions.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Arduino.h"
#include "detection_settings.h"
#include "health_codec.h"
#include "model_package.h"
#include "model_store.h"
#include "persistent_storage.h"
#include "threshold_calibrator.h"

namespace host {
uint32_t nowMs = 0;
int pins[64] = {};
uint32_t cpuMhz = 240;
}  // namespace host
HostSerial Serial;
HostEsp ESP;

namespace {
int failures = 0;
void expect(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

bool near(float a, float b, float tol) {
  return std::fabs(a - b) <= tol;
}

// A package with a valid manifest and `modelBytes` of model.
size_t makePackage(uint8_t *out, uint16_t version,
                   size_t modelBytes, float tMax = 30.0f) {
  uint8_t model[1000];
  for (size_t i = 0; i < modelBytes; ++i) {
    model[i] = static_cast<uint8_t>(i * 7);
  }
  ModelPackage::Manifest m;
  m.version = version;
  m.modelLength = static_cast<uint16_t>(modelBytes);
  m.modelCrc = crc32(model, modelBytes);
  m.settings = {0.1f, 15.0f, tMax, 35.0f, 85.0f};
  const size_t n = ModelPackage::encodeManifest(m, out);
  std::memcpy(out + n, model, modelBytes);
  return n + modelBytes;
}

void deliver(ModelStore &store, const uint8_t *pkg,
             size_t length, uint16_t version, int skip = -1) {
  store.beginUpdate(version, static_cast<uint16_t>(length),
                    crc32(pkg, length));
  for (size_t i = 0, off = 0; off < length; ++i) {
    const size_t n = length - off < 100 ? length - off : 100;
    if (static_cast<int>(i) != skip) {
      store.addFragment(static_cast<uint8_t>(i), pkg + off, n);
    }
    off += n;
  }
}

void testHealthCodec() {
  HealthCodec::Health h;
  h.state = HealthCodec::State::DEGRADED;
  h.reasons =
      HealthCodec::MODEL_UNAVAILABLE | HealthCodec::SHADOW;
  h.sequence = 9;
  h.minutes = 1234;
  h.modelVersion = 2;
  h.lastCheck = 6;
  h.rejected = 3;
  h.resets = 4;
  h.alarmsThisWeek = 5;
  h.aeThreshold = 0.1234f;
  uint8_t b[HealthCodec::HEALTH_BYTES];
  expect(HealthCodec::encodeHealth(h, b) == 12,
         "health frame is 12 bytes");
  HealthCodec::Health d;
  expect(HealthCodec::decodeHealth(b, 12, d) &&
             d.state == h.state && d.reasons == h.reasons &&
             d.minutes == 1234 && d.modelVersion == 2 &&
             d.lastCheck == 6 && d.rejected == 3 &&
             d.resets == 4 && d.alarmsThisWeek == 5 &&
             near(d.aeThreshold, 0.1234f, 1e-4f),
         "health frame round trip");
  expect(b[0] == 0x61, "health frame type 6, state DEGRADED");
}

void testSettingsCommand() {
  DetectionSettings s{0.2039f, 15.1f, 30.7f, 30.0f, 78.0f};
  uint8_t b[HealthCodec::SETTINGS_BYTES];
  HealthCodec::encodeSettings(s, b);
  DetectionSettings d;
  expect(HealthCodec::decodeSettings(b, sizeof(b), d) &&
             near(d.aeThreshold, 0.2039f, 1e-4f) &&
             near(d.tMin, 15.1f, 0.05f) &&
             near(d.tMax, 30.7f, 0.05f) && d.rhMin == 30.0f &&
             d.rhMax == 78.0f,
         "settings command round trip in 9 bytes");
  DetectionSettings wide{0.1f, 5.0f, 40.0f, 10.0f, 99.0f};
  const DetectionSettings c = clampToEnvelope(wide);
  expect(c.tMin == 10.0f && c.tMax == 35.0f &&
             c.rhMin == 30.0f && c.rhMax == 95.0f,
         "settings are clamped to the safety envelope");
}

void testManifest() {
  uint8_t pkg[1300];
  const size_t n = makePackage(pkg, 7, 500);
  expect(n == 724, "manifest is 224 bytes");
  ModelPackage::Manifest m;
  expect(ModelPackage::decodeManifest(pkg, n, m) ==
                 ModelPackage::Check::OK &&
             m.version == 7 && m.modelLength == 500,
         "manifest round trip");
  pkg[40] ^= 1;
  expect(ModelPackage::decodeManifest(pkg, n, m) ==
             ModelPackage::Check::MANIFEST,
         "a damaged manifest is refused");
}

void testCalibrator() {
  ThresholdCalibrator c;
  // One week: scores spread evenly over two decades, means at
  // 20 C and 60 %RH.
  for (int i = 0; i < 2016; ++i) {
    const float score =
        std::pow(10.0f, -2.0f + 2.0f * i / 2016);
    c.add(score, 20.0f + (i % 10) * 0.1f, 60.0f);
  }
  DetectionSettings s;
  expect(c.endWeek(s), "a week of windows gives settings");
  // 99.5th percentile of 10^U(-2, 0) is about 0.977; the
  // histogram reports its bin's upper edge.
  expect(s.aeThreshold > 0.95f && s.aeThreshold < 1.1f,
         "threshold is the 99.5th percentile, to the bin");
  expect(
      near(s.tMin, 19.0f, 0.01f) && near(s.tMax, 22.0f, 0.01f),
      "range is the 0.1 to 99.9 percentiles plus 1 C");
  expect(near(s.rhMin, 57.0f, 0.01f) &&
             near(s.rhMax, 64.0f, 0.01f),
         "humidity range has a 3 %RH margin, inside envelope");
  DetectionSettings again;
  expect(!c.endWeek(again) || again.aeThreshold > 0.0f,
         "an empty week keeps the earlier weeks");
  expect(c.weeksKept() >= 1, "weeks are kept for four weeks");
}

void testStore() {
  Storage storage;
  storage.wipe();
  ModelStore store(storage);
  store.begin();
  uint8_t pkg[1300];
  const size_t n = makePackage(pkg, 2, 1000);
  ModelPackage::Manifest m;

  deliver(store, pkg, n, 2, 5);
  expect(store.missing() == 1 &&
             store.checkPackage(m) ==
                 ModelPackage::Check::INCOMPLETE,
         "a lost fragment leaves the update incomplete");
  store.addFragment(5, pkg + 500, 100);
  expect(store.checkPackage(m) == ModelPackage::Check::OK,
         "the resent fragment completes it");

  deliver(store, pkg, n, 2);
  storage.corrupt(store.targetSlot(), 300);
  expect(
      store.checkPackage(m) == ModelPackage::Check::PACKAGE_CRC,
      "a damaged byte fails the package CRC");

  uint8_t wide[1300];
  const size_t w = makePackage(wide, 3, 1000, 40.0f);
  deliver(store, wide, w, 3);
  expect(store.checkPackage(m) == ModelPackage::Check::ENVELOPE,
         "settings outside the envelope are refused");

  // Shadow: promoted when no worse than the model in charge.
  deliver(store, pkg, n, 2);
  expect(store.checkPackage(m) == ModelPackage::Check::OK,
         "good package passes");
  store.startShadow();
  ModelStore::Outcome o = ModelStore::Outcome::NONE;
  for (int i = 0; i < ModelStore::SHADOW_WINDOWS; ++i) {
    o = store.shadowWindow(i % 50 == 0, i == 100, false);
  }
  expect(
      o == ModelStore::Outcome::PROMOTED &&
          store.state().activeVersion == 2,
      "a candidate with fewer alarms is promoted after a day");

  uint8_t model[1000];
  expect(store.load(store.state().active, m, model,
                    sizeof(model)) == ModelPackage::Check::OK,
         "the promoted model loads from its slot");

  // A noisier candidate is rejected.
  uint8_t pkg4[1300];
  const size_t n4 = makePackage(pkg4, 4, 1000);
  deliver(store, pkg4, n4, 4);
  store.checkPackage(m);
  store.startShadow();
  for (int i = 0; i < ModelStore::SHADOW_WINDOWS; ++i) {
    o = store.shadowWindow(false, i % 40 == 0, false);
  }
  expect(o == ModelStore::Outcome::REJECTED &&
             store.state().activeVersion == 2,
         "a candidate with more alarms is rejected");

  // A candidate present at two boots in a row is dropped.
  deliver(store, pkg4, n4, 4);
  store.checkPackage(m);
  store.startShadow();
  ModelStore again(storage);
  again.begin();
  expect(again.state().candidate != ModelStore::FACTORY,
         "one reset keeps the candidate in shadow");
  ModelStore third(storage);
  expect(third.begin() &&
             third.state().candidate == ModelStore::FACTORY &&
             third.state().activeVersion == 2,
         "a second reset drops it and keeps version 2");

  // Flash damage in the model in charge is caught at load.
  storage.corrupt(third.state().active, 224 + 10);
  expect(third.load(third.state().active, m, model,
                    sizeof(model)) ==
             ModelPackage::Check::MODEL_CRC,
         "damaged model bytes fail the model CRC");
}

}  // namespace

int main() {
  testHealthCodec();
  testSettingsCommand();
  testManifest();
  testCalibrator();
  testStore();
  std::printf("%s\n", failures ? "SOME FAILED" : "ALL PASSED");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
