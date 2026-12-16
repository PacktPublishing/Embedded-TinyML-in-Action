#pragma once
// Minimal Arduino stand-in for compiling the Chapter 10 sketch
// on a desktop.
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <chrono>
#include <cstdio>
#include <cstring>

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
  void print(const char *s) { std::fputs(s, stdout); }
  void flush() { std::fflush(stdout); }
  int printf(const char *fmt, ...) {
    va_list args;
    va_start(args, fmt);
    const int n = std::vprintf(fmt, args);
    va_end(args);
    return n;
  }
};
extern HostSerial Serial;

// ESP32 system calls used by the sketch. The desktop has no
// fixed heap, task stack, or CPU clock, so these report nominal
// values; getCycleCount() counts desktop nanoseconds.
struct HostEsp {
  uint32_t getFreeHeap() const { return 300000; }
  uint32_t getCycleCount() const {
    using namespace std::chrono;
    return static_cast<uint32_t>(
        duration_cast<nanoseconds>(
            steady_clock::now().time_since_epoch())
            .count());
  }
};
namespace host {
extern uint32_t cpuMhz;
}
inline uint32_t getCpuFrequencyMhz() { return host::cpuMhz; }
inline bool setCpuFrequencyMhz(uint32_t mhz) {
  host::cpuMhz = mhz;
  return true;
}
extern HostEsp ESP;
inline uint32_t uxTaskGetStackHighWaterMark(void *) {
  return 0;
}
