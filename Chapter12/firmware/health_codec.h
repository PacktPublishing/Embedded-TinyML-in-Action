#pragma once

#include <stddef.h>
#include <stdint.h>

#include "detection_settings.h"

// Chapter 12 additions to the Chapter 11 frame format: a health
// frame that replaces the plain heartbeat, a one-byte poll that
// collects queued downlinks, and the commands that carry new
// settings and model updates.
namespace HealthCodec {

constexpr uint8_t HEALTH = 0x6;
constexpr uint8_t POLL = 0x7;
constexpr size_t HEALTH_BYTES = 12;

enum class State : uint8_t {
  NORMAL = 0,
  DEGRADED = 1,
  SAFE = 2
};

// Why the device is not simply NORMAL, or what it is doing.
enum Reason : uint8_t {
  SENSOR_FAILED = 0x01,      // no valid reading for 10 minutes
  MODEL_UNAVAILABLE = 0x02,  // range threshold only
  FACTORY_FALLBACK = 0x04,   // an updated model failed at boot
  SHADOW = 0x08,             // a candidate model is on trial
  RECEIVING = 0x10,          // an update is arriving
  RECALIBRATED = 0x20,       // settings learned on the device
};

struct Health {
  State state = State::NORMAL;
  uint8_t reasons = 0;
  uint8_t sequence = 0;
  uint16_t minutes = 0;
  uint16_t modelVersion = 1;
  uint8_t lastCheck = 0;  // result of the last update
  uint8_t rejected = 0;   // updates refused so far
  uint8_t resets = 0;
  uint8_t alarmsThisWeek = 0;
  float aeThreshold = 0.0f;  // sent in 1/10000 steps
};

size_t encodeHealth(const Health &h, uint8_t *out);
bool decodeHealth(const uint8_t *in, size_t length, Health &h);

// Downlink commands.
enum Command : uint8_t {
  SET_SETTINGS = 0x12,     // 9 bytes: new detection settings
  UPDATE_BEGIN = 0x20,     // 9 bytes: version, length, CRC
  UPDATE_FRAGMENT = 0x21,  // 2 + up to 100 bytes
};
constexpr size_t SETTINGS_BYTES = 9;
constexpr size_t BEGIN_BYTES = 9;

size_t encodeSettings(const DetectionSettings &s, uint8_t *out);
bool decodeSettings(const uint8_t *in, size_t length,
                    DetectionSettings &s);

}  // namespace HealthCodec
