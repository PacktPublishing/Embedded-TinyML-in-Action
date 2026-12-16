#include "sim_server.h"

#include "health_codec.h"
#include "model_package.h"
#include "model_store.h"

namespace SimServer {

bool sendPackage(VirtualLoRaLink &link, uint16_t version,
                 const uint8_t *package, size_t length,
                 int corruptFragment, int skipFragment) {
  const uint32_t crc = crc32(package, length);
  const uint8_t begin[HealthCodec::BEGIN_BYTES] = {
      HealthCodec::UPDATE_BEGIN,
      static_cast<uint8_t>(version >> 8),
      static_cast<uint8_t>(version & 0xFF),
      static_cast<uint8_t>(length >> 8),
      static_cast<uint8_t>(length & 0xFF),
      static_cast<uint8_t>(crc >> 24),
      static_cast<uint8_t>(crc >> 16),
      static_cast<uint8_t>(crc >> 8),
      static_cast<uint8_t>(crc & 0xFF)};
  if (!link.queueDownlink(begin, sizeof(begin))) return false;
  const size_t n = ModelStore::FRAGMENT_BYTES;
  uint8_t frame[2 + ModelStore::FRAGMENT_BYTES];
  for (size_t i = 0, offset = 0; offset < length; ++i) {
    const size_t part =
        length - offset < n ? length - offset : n;
    frame[0] = HealthCodec::UPDATE_FRAGMENT;
    frame[1] = static_cast<uint8_t>(i);
    for (size_t k = 0; k < part; ++k) {
      frame[2 + k] = package[offset + k];
    }
    if (static_cast<int>(i) == corruptFragment)
      frame[2 + 7] ^= 0x01;
    offset += part;
    if (static_cast<int>(i) == skipFragment) continue;
    if (!link.queueDownlink(frame, 2 + part)) return false;
  }
  return true;
}

bool sendSettings(VirtualLoRaLink &link,
                  const DetectionSettings &s) {
  uint8_t frame[HealthCodec::SETTINGS_BYTES];
  HealthCodec::encodeSettings(s, frame);
  return link.queueDownlink(frame, sizeof(frame));
}

}  // namespace SimServer
