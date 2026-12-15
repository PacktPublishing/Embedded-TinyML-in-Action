// Host-side laboratory for Chapter 6.
//
//   vibration_lab dataset <out.csv> <seed>
//   vibration_lab soak    <out.csv> <seed> <machines> <windows>
//
// Generates the window dataset with the same simulator and streaming feature
// code that run on the ESP32, so the model is trained on exactly the features
// the firmware computes.
//
// Healthy machines run for 48 windows each. Faulty machines run for 24
// windows each with one fault at a severity between 0.05 (barely visible)
// and 1.0 (severe).

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

#include "../firmware/motor_vibration_sim.h"
#include "../firmware/vibration_config.h"
#include "../firmware/vibration_features.h"

namespace {

constexpr int HEALTHY_MACHINES = 500;
constexpr int HEALTHY_WINDOWS = 48;
constexpr int FAULT_MACHINES_PER_TYPE = 120;
constexpr int FAULT_WINDOWS = 24;

const MotorFault kFaults[] = {MotorFault::Imbalance, MotorFault::Misalignment,
                              MotorFault::Looseness, MotorFault::BearingWear};

void writeHeader(std::ofstream &out) {
  out << "machine,fault,severity,window,load";
  for (size_t i = 0; i < VibrationConfig::FEATURE_COUNT; ++i) out << ",f" << i;
  out << "\n";
}

void runMachine(std::ofstream &out, int machine, uint32_t seed, MotorFault fault,
                float severity, int windows) {
  MotorVibrationSim sim(seed);
  sim.setFault(fault, severity);
  StreamingFeatures features;
  char line[512];
  for (int w = 0; w < windows; ++w) {
    sim.beginWindow();
    features.begin(sim.reportedSpeedHz());
    while (!features.complete()) features.add(sim.step());
    const FeatureVector f = features.compute();
    int n = std::snprintf(line, sizeof(line), "%d,%s,%.3f,%d,%.3f", machine,
                          motorFaultName(fault), severity, w, sim.load());
    for (size_t i = 0; i < VibrationConfig::FEATURE_COUNT; ++i) {
      n += std::snprintf(line + n, sizeof(line) - n, ",%.6f", f.values[i]);
    }
    out << line << "\n";
  }
}

}  // namespace

int main(int argc, char **argv) {
  const bool dataset = argc >= 4 && std::strcmp(argv[1], "dataset") == 0;
  const bool soak = argc >= 6 && std::strcmp(argv[1], "soak") == 0;
  if (!dataset && !soak) {
    std::fprintf(stderr,
                 "usage: vibration_lab dataset <out.csv> <seed>\n"
                 "       vibration_lab soak <out.csv> <seed> <machines> <windows>\n");
    return 1;
  }
  std::ofstream out(argv[2]);
  const uint32_t seed = static_cast<uint32_t>(std::strtoul(argv[3], nullptr, 10));
  SimRandom picker(seed);
  writeHeader(out);

  if (soak) {
    // Long healthy runs (one window per simulated minute) for measuring
    // false alarms per day.
    const int machines = std::atoi(argv[4]);
    const int windows = std::atoi(argv[5]);
    for (int m = 0; m < machines; ++m) {
      runMachine(out, m, picker.next(), MotorFault::None, 0.0f, windows);
    }
    std::printf("Wrote %d healthy machines x %d windows to %s\n", machines, windows, argv[2]);
    return 0;
  }

  int machine = 0;
  for (int m = 0; m < HEALTHY_MACHINES; ++m, ++machine) {
    runMachine(out, machine, picker.next(), MotorFault::None, 0.0f, HEALTHY_WINDOWS);
  }
  for (MotorFault fault : kFaults) {
    for (int m = 0; m < FAULT_MACHINES_PER_TYPE; ++m, ++machine) {
      const float severity = picker.uniform(0.05f, 1.0f);
      runMachine(out, machine, picker.next(), fault, severity, FAULT_WINDOWS);
    }
  }
  std::printf("Wrote %d machines to %s\n", machine, argv[2]);
  return 0;
}
