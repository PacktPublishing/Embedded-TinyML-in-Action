#pragma once

#include <stddef.h>
#include <stdint.h>

#include "detection_settings.h"

// A model update as it travels to the device: a fixed-size
// manifest followed by the TensorFlow Lite model. The manifest
// carries everything that must change with the model, so a new
// model can never run with an old scaler or threshold, and a
// known input with its expected score, so the device can check
// that the model behaves as it did on the server.
namespace ModelPackage {

constexpr uint32_t MAGIC = 0x314D4847;  // "GHM1"
constexpr size_t FEATURES = 13;
// 224 bytes, so the model that follows stays 16-byte aligned.
constexpr size_t MANIFEST_BYTES = 224;
// A model slot is two 4 KB flash sectors.
constexpr size_t MAX_MODEL_BYTES = 8192 - MANIFEST_BYTES;
constexpr size_t MAX_BYTES = MANIFEST_BYTES + MAX_MODEL_BYTES;

struct Manifest {
  uint16_t version = 0;
  uint16_t modelLength = 0;
  uint32_t modelCrc = 0;
  DetectionSettings settings{};
  float inputScale = 0.0f;
  int32_t inputZeroPoint = 0;
  float outputScale = 0.0f;
  int32_t outputZeroPoint = 0;
  float featureMean[FEATURES] = {};
  float featureScale[FEATURES] = {};
  float parityInput[FEATURES] = {};  // raw window features
  float parityScore = 0.0f;  // the score the server computed
  float parityTolerance = 0.0f;
};

// Why a package was refused, in the order the checks run.
enum class Check : uint8_t {
  OK = 0,
  INCOMPLETE,   // fragments still missing
  PACKAGE_CRC,  // bytes damaged on the way
  MANIFEST,     // wrong magic, CRC, or sizes
  MODEL_CRC,    // model bytes do not match the manifest
  ENVELOPE,     // settings outside the safety envelope
  LOAD,         // TensorFlow Lite Micro refused the model
  PARITY,       // the model scores the known input wrongly
};
const char *checkName(Check c);

size_t encodeManifest(const Manifest &m, uint8_t *out);
Check decodeManifest(const uint8_t *in, size_t length,
                     Manifest &m);

}  // namespace ModelPackage

uint32_t crc32(const uint8_t *data, size_t length);
