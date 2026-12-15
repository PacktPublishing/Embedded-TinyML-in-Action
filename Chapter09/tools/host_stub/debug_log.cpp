#include <cstdarg>
#include <cstdio>

// TensorFlow Lite Micro log output for desktop tools.
extern "C" void DebugLog(const char *format, va_list args) {
  std::vfprintf(stderr, format, args);
}
