#pragma once
// Minimal Arduino stand-in for compiling the Chapter 9 sketch
// on a desktop.
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>

#define HIGH 1
#define LOW 0
#define INPUT 0
#define INPUT_PULLDOWN 2

namespace host {
extern uint32_t nowMs;
extern int pins[64];
}  // namespace host

inline void pinMode(uint8_t, uint8_t) {}
inline int digitalRead(uint8_t pin) {
  return host::pins[pin];
}
inline uint32_t millis() {
  return host::nowMs;
}
// Desktop timings are meaningless for the ESP32, so micros()
// reports the simulated clock only.
inline uint32_t micros() {
  return host::nowMs * 1000u;
}
inline void delay(uint32_t ms) {
  host::nowMs += ms;
}

struct HostSerial {
  void begin(unsigned long) {}
  void println(const char *s) { std::printf("%s\n", s); }
  void println() { std::printf("\n"); }
  int printf(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const int n = std::vprintf(fmt, args);
    va_end(args);
    return n;
  }
};
extern HostSerial Serial;

// ESP32 system calls used by the Chapter 9 sketch. The desktop
// has no fixed heap or task stack, so both report nominal
// values.
struct HostEsp {
  uint32_t getFreeHeap() const { return 300000; }
};
extern HostEsp ESP;
inline uint32_t uxTaskGetStackHighWaterMark(void *) {
  return 0;
}
