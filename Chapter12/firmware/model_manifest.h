#pragma once

#include <stddef.h>
#include <stdint.h>

// Everything the firmware and a model must agree on. A manifest
// is generated together with the model bytes, so the two cannot
// drift apart without the checksum noticing.
struct ModelManifest {
  const char *name;
  const char *version;
  const unsigned char *data;  // model bytes, 16-byte aligned
  size_t length;
  uint32_t crc32;    // CRC-32 of the model bytes
  uint8_t inputs;    // features the model expects
  uint8_t outputs;   // values the model produces
  float inputScale;  // INT8 quantisation of the input
  int32_t inputZeroPoint;
  float outputScale;  // INT8 quantisation of the output
  int32_t outputZeroPoint;
  float threshold;           // anomaly threshold for this model
  const float *featureMean;  // standardisation used in training
  const float *featureScale;
};

uint32_t crc32(const unsigned char *data, size_t length);
