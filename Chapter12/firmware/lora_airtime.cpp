#include "lora_airtime.h"

uint32_t loraTimeOnAirUs(size_t phyBytes, uint8_t sf) {
  const uint32_t symbolUs = (1u << sf) * 8u;  // 2^SF / 125 kHz
  const int de = sf >= 11 ? 1 : 0;
  const int num = 8 * static_cast<int>(phyBytes) - 4 * sf + 28 +
                  16;  // CRC on, explicit header
  const int den = 4 * (sf - 2 * de);
  const int blocks = num > 0 ? (num + den - 1) / den : 0;
  const uint32_t payloadSymbols = 8 + blocks * 5;  // CR 4/5
  // Preamble: 8 programmed symbols plus 4.25.
  const uint32_t preambleUs = (8 * 4 + 17) * symbolUs / 4;
  return preambleUs + payloadSymbols * symbolUs;
}

size_t loraMaxPayload(uint8_t sf) {
  if (sf <= 8) return 222;
  if (sf == 9) return 115;
  return 51;
}
