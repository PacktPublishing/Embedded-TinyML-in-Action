// Chapter 12 fault-injection campaign. Runs the resilient
// monitor on the desktop, with real TensorFlow Lite Micro
// kernels, through thirteen scenarios: seasons, server
// settings, a good model update, five faulty updates, resets,
// flash damage, a tensor arena that is too small, and a dead
// sensor. Each scenario runs for four simulated days. Time in
// alarm on day three, when nothing is wrong, is false alarm; on
// day four two real faults check that the monitor still detects
// them. The greenhouse runs for a day before the device starts,
// so it starts settled.
//   fault_campaign <results.json>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "Arduino.h"
#include "greenhouse_sim.h"
#include "monitor.h"
#include "sim_server.h"
#include "test_packages.h"
#include "update_package.h"

namespace host {
uint32_t nowMs = 0;
int pins[64] = {};
uint32_t cpuMhz = 240;
}  // namespace host
HostSerial Serial;
HostEsp ESP;
extern "C" void DebugLog(const char *s) {
  std::fputs(s, stderr);
}

namespace {

constexpr uint32_t SAMPLE_MS = 30000;
constexpr uint32_t HOUR = 120;  // samples
constexpr uint32_t DAY = 24 * HOUR;
// Time in alarm is counted on day 3, once updates have
// settled; nothing is wrong that day. On day 4 a vent sticks
// shut from 10:00 to 18:00, and the sensor sticks from 20:00 to
// 23:00.
constexpr uint32_t COUNT_START = 2 * DAY;
constexpr uint32_t COUNT_END = 3 * DAY;
constexpr uint32_t VENT_START = 3 * DAY + 4 * HOUR;
constexpr uint32_t VENT_END = 3 * DAY + 12 * HOUR;
constexpr uint32_t STUCK_START = 3 * DAY + 14 * HOUR;
constexpr uint32_t STUCK_END = 3 * DAY + 17 * HOUR;
constexpr uint32_t TOTAL = 4 * DAY;

// Whether, and how soon, an alarm followed a fault's visible
// effect.
struct Detection {
  int onset = -1;  // first sample with a visible effect
  int found = -1;  // first sample in alarm after it
  bool alreadyInAlarm = false;
  void update(uint32_t i, uint32_t start, uint32_t end,
              bool visible, bool alarm) {
    if (i < start || i >= end || found >= 0) return;
    if (onset < 0 && visible) {
      onset = static_cast<int>(i);
      alreadyInAlarm = alarm;
    }
    if (onset >= 0 && alarm) found = static_cast<int>(i);
  }
  std::string describe() const {
    if (onset < 0) return "no visible effect";
    if (alreadyInAlarm) return "already in alarm";
    if (found < 0) return "missed";
    char text[24];
    std::snprintf(text, sizeof(text), "%d min",
                  (found - onset) * 30 / 60);
    return text;
  }
};

alignas(16) uint8_t arena[ARENA_BYTES_OVERRIDE];
alignas(16) uint8_t shadowArena[ARENA_BYTES_OVERRIDE];

struct Run {
  Storage storage;
  VirtualLoRaLink lora{9};
  GreenhouseSim greenhouse{4242, 6.0f};
  std::unique_ptr<Monitor> monitor;
  size_t arenaLimit = 0;

  void boot() {
    monitor.reset();
    Monitor::Options options;
    options.startMinute = 360;  // 06:00
    monitor.reset(new Monitor(storage, lora, arena, shadowArena,
                              sizeof(arena), options));
    if (arenaLimit) monitor->limitArena(arenaLimit);
    monitor->begin();
  }
};

struct Scenario {
  const char *name;
  const char *injected;
  float seasonDay;
  // Called before each sample, with the sample number.
  std::function<void(Run &, uint32_t)> event;
  size_t arenaLimit = 0;
};

const char *stateName(HealthCodec::State s) {
  switch (s) {
    case HealthCodec::State::NORMAL:
      return "NORMAL";
    case HealthCodec::State::DEGRADED:
      return "DEGRADED";
    case HealthCodec::State::SAFE:
      return "SAFE";
  }
  return "?";
}

void sendGood(Run &r, int corrupt = -1) {
  SimServer::sendPackage(r.lora, UpdatePackage::VERSION,
                         UpdatePackage::DATA,
                         UpdatePackage::LENGTH, corrupt);
}

}  // namespace

int main(int argc, char **argv) {
  if (argc < 2) return EXIT_FAILURE;
  const float SPRING = 110.0f, SUMMER = 200.0f;

  std::vector<Scenario> scenarios = {
      {"factory model, spring", "none", SPRING,
       [](Run &, uint32_t) {}},
      {"factory model, summer", "season", SUMMER,
       [](Run &, uint32_t) {}},
      {"server settings", "settings sent at 08:00", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) {
           SimServer::sendSettings(
               r.lora, UpdatePackage::SERVER_SETTINGS);
         }
       }},
      {"model update", "version 2 sent at 08:00", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) sendGood(r);
       }},
      {"damaged fragment", "fragment 20 altered", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) sendGood(r, 20);
       }},
      {"lost fragment", "fragment 30 never sent", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) {
           SimServer::sendPackage(
               r.lora, UpdatePackage::VERSION,
               UpdatePackage::DATA, UpdatePackage::LENGTH, -1,
               30);
         }
       }},
      {"wrong scaler", "version 3, means shifted 5 C", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) {
           SimServer::sendPackage(
               r.lora, 3, TestPackages::WRONG_SCALER,
               TestPackages::WRONG_SCALER_LENGTH);
         }
       }},
      {"outside the envelope", "version 4, limit 40 C", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) {
           SimServer::sendPackage(
               r.lora, 4, TestPackages::OUTSIDE_ENVELOPE,
               TestPackages::OUTSIDE_ENVELOPE_LENGTH);
         }
       }},
      {"unsupported model", "version 5, float32 model", SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) {
           SimServer::sendPackage(
               r.lora, 5, TestPackages::FLOAT_MODEL,
               TestPackages::FLOAT_MODEL_LENGTH);
         }
       }},
      {"resets in shadow", "two resets after the update",
       SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) sendGood(r);
         if (i == 8 * HOUR || i == 14 * HOUR) {
           Serial.println("  (reset)");
           r.boot();
         }
       }},
      {"flash damage", "model v2 bytes altered, then reset",
       SUMMER,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) sendGood(r);
         if (i == 2 * DAY) {
           const uint8_t slot =
               r.monitor->store().state().active;
           r.storage.corrupt(slot, 1000);
           Serial.println("  (flash damaged, reset)");
           r.boot();
         }
       }},
      {"arena too small", "512 B tensor arena", SPRING,
       [](Run &, uint32_t) {}, 512},
      {"sensor dead", "no readings 08:00 to 10:00", SPRING,
       [](Run &r, uint32_t i) {
         if (i == 2 * HOUR) {
           r.greenhouse.setSensorFault(SensorFault::Dead);
         }
         if (i == 4 * HOUR) {
           r.greenhouse.setSensorFault(SensorFault::None);
         }
       }},
  };

  FILE *json = std::fopen(argv[1], "w");
  std::fprintf(json, "[\n");
  bool first = true;
  for (const Scenario &s : scenarios) {
    Run r;
    r.storage.wipe();
    // A fault-free twin shows whether a fault has a visible
    // effect, as in Chapter 5.
    GreenhouseSim twin(4242, 6.0f);
    r.greenhouse.setSeasonDay(s.seasonDay);
    twin.setSeasonDay(s.seasonDay);
    r.arenaLimit = s.arenaLimit;
    // A day for the greenhouse to settle before the device
    // starts.
    for (uint32_t i = 0; i < DAY; ++i) {
      r.greenhouse.step();
      twin.step();
    }
    std::printf("\n=== %s: %s (day %.0f)\n", s.name, s.injected,
                s.seasonDay);
    r.boot();
    uint32_t alarmWindows = 0;  // day 3, in samples
    Detection vent, stuck;
    for (uint32_t i = 0; i < TOTAL; ++i) {
      s.event(r, i);
      if (i == VENT_START) {
        r.greenhouse.setVentStuckClosed(true);
        std::printf("  (vent stuck closed)\n");
      }
      if (i == VENT_END) r.greenhouse.setVentStuckClosed(false);
      if (i == STUCK_START) {
        r.greenhouse.setSensorFault(SensorFault::Stuck);
        std::printf("  (sensor stuck)\n");
      }
      if (i == STUCK_END) {
        r.greenhouse.setSensorFault(SensorFault::None);
      }
      const ClimateSample raw = r.greenhouse.step();
      twin.step();
      r.monitor->onSample(raw, r.greenhouse.hourOfDay(),
                          i * SAMPLE_MS);
      const bool alarm = r.monitor->alarmActive();
      if (i >= COUNT_START && i < COUNT_END && alarm) {
        ++alarmWindows;
      }
      const bool ventVisible =
          std::fabs(r.greenhouse.airTemperatureC() -
                    twin.airTemperatureC()) > 1.0f;
      vent.update(i, VENT_START, VENT_END, ventVisible, alarm);
      stuck.update(i, STUCK_START, STUCK_END, true, alarm);
    }
    const ModelStore::State &st = r.monitor->store().state();
    std::fprintf(
        json,
        "%s  {\"name\": \"%s\", \"injected\": \"%s\", "
        "\"season_day\": %.0f, \"state\": \"%s\", "
        "\"model_version\": %u, \"last_check\": \"%s\", "
        "\"rejected\": %u, \"resets\": %u, "
        "\"alarm_hours_day3\": %.1f, "
        "\"vent_stuck\": \"%s\", \"sensor_stuck\": \"%s\", "
        "\"frames\": %lu}",
        first ? "" : ",\n", s.name, s.injected, s.seasonDay,
        stateName(r.monitor->state()), st.activeVersion,
        ModelPackage::checkName(
            static_cast<ModelPackage::Check>(st.lastCheck)),
        st.rejected, st.resets, alarmWindows / 120.0,
        vent.describe().c_str(), stuck.describe().c_str(),
        static_cast<unsigned long>(r.monitor->framesSent()));
    first = false;
  }
  std::fprintf(json, "\n]\n");
  std::fclose(json);
  return EXIT_SUCCESS;
}
