#pragma once

#include <stddef.h>
#include <stdint.h>

// LoRa time on air, from the formula in Semtech's SX1276
// datasheet: 125 kHz bandwidth, coding rate 4/5, explicit
// header, CRC on, 8 preamble symbols, and low data rate
// optimisation for spreading factors 11 and 12.
uint32_t loraTimeOnAirUs(size_t phyBytes, uint8_t sf);

// LoRaWAN adds at least 13 bytes of headers and integrity check
// to the application payload.
constexpr size_t LORAWAN_OVERHEAD_BYTES = 13;

// Largest application payload in EU863-870 for a spreading
// factor at 125 kHz (LoRaWAN Regional Parameters).
size_t loraMaxPayload(uint8_t sf);
