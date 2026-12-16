// Runs the Chapter 11 sketch on a desktop with real TensorFlow
// Lite Micro kernels and a scripted button schedule.
//   run_sketch <seconds> [pin:start:end ...]
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "Arduino.h"

namespace host {
uint32_t nowMs = 0;
int pins[64] = {};
uint32_t cpuMhz = 240;
}  // namespace host
HostSerial Serial;
HostEsp ESP;

extern "C" void DebugLog(const char *s) {
  std::fputs(s, stdout);
}

#include "../../firmware/Chapter11_EventReporting.ino"

int main(int argc, char **argv) {
  const uint32_t seconds =
      argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 30;
  struct Press {
    int pin;
    uint32_t start, end;
  };
  std::vector<Press> presses;
  for (int i = 2; i < argc; ++i) {
    Press p{};
    std::sscanf(argv[i], "%d:%u:%u", &p.pin, &p.start, &p.end);
    presses.push_back(p);
  }
  setup();
  for (; host::nowMs < seconds * 1000u; host::nowMs += 10) {
    for (const Press &p : presses) {
      host::pins[p.pin] = (host::nowMs >= p.start * 1000u &&
                           host::nowMs < p.end * 1000u)
                              ? 1
                              : 0;
    }
    loop();
  }
  return 0;
}
