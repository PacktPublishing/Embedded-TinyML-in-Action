#pragma once
// Desktop stand-in for the Adafruit DHT library: every read
// succeeds immediately.
#include <cstdint>

#define DHT22 22

class DHT {
 public:
  DHT(uint8_t, uint8_t) {}
  void begin() {}
  bool read(bool = false) { return true; }
};
