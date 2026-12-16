// Chapter 12: Designing resilient embedded and IoT systems with
// TinyML.
//
// The greenhouse monitor of Chapters 5 and 11, made resilient.
// It starts in midsummer with the factory model, which was
// trained in spring. The simulated server can send new
// settings or a new model; the device checks a new model, runs
// it in shadow for a day, and only then lets it take over. It
// keeps working, with less, when the model or the sensor
// fails, and reports its own health instead of a plain
// heartbeat. Its state survives a reset (press the ESP32's
// reset button).

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include "config.h"
#include "greenhouse_sim.h"
#include "monitor.h"
#include "radio_link.h"
#include "sim_controls.h"
#include "sim_server.h"
#include "update_package.h"

alignas(16) uint8_t arena[Config::ARENA_BYTES];
alignas(16) uint8_t shadowArena[Config::ARENA_BYTES];

GreenhouseSim greenhouse(Config::SIMULATION_SEED,
                         Config::START_HOUR);
SimControls controls;
Storage storage;
VirtualLoRaLink lora(Config::SPREADING_FACTOR);
Monitor::Options monitorOptions() {
  Monitor::Options o;
  o.startMinute =
      static_cast<uint32_t>(Config::START_HOUR * 60);
  return o;
}
Monitor monitor(storage, lora, arena, shadowArena,
                sizeof(arena), monitorOptions());

uint32_t samples = 0;
uint32_t lastSampleMs = 0;
bool settingsHeld = false;
bool updateHeld = false;

uint32_t simMs() { return samples * Config::SIM_MS_PER_SAMPLE; }

// The simulated server, driven by two pushbuttons.
void serverControls() {
  const bool settings =
      digitalRead(Config::PIN_SEND_SETTINGS) == HIGH;
  if (settings && !settingsHeld) {
    SimServer::sendSettings(lora,
                            UpdatePackage::SERVER_SETTINGS);
    Serial.println("SERVER: new settings queued");
  }
  settingsHeld = settings;

  const bool update =
      digitalRead(Config::PIN_SEND_UPDATE) == HIGH;
  if (update && !updateHeld) {
    const bool corrupt =
        digitalRead(Config::PIN_CORRUPT_UPDATE) == HIGH;
    SimServer::sendPackage(
        lora, UpdatePackage::VERSION, UpdatePackage::DATA,
        UpdatePackage::LENGTH, corrupt ? 20 : -1);
    Serial.printf("SERVER: model v%u queued%s\n",
                  UpdatePackage::VERSION,
                  corrupt ? ", fragment 20 damaged" : "");
  }
  updateHeld = update;
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
  controls.begin();
  for (uint8_t pin :
       {Config::PIN_CORRUPT_UPDATE, Config::PIN_SEND_SETTINGS,
        Config::PIN_SEND_UPDATE}) {
    pinMode(pin, INPUT_PULLDOWN);
  }
  greenhouse.setSeasonDay(Config::SEASON_DAY);
  Serial.println("Chapter 12 resilient greenhouse monitor.");
  Serial.printf(
      "Season: day %.0f, outside %+.1f C from the "
      "training season\n",
      Config::SEASON_DAY, greenhouse.seasonShiftC());
  monitor.begin();
}

void loop() {
  const uint32_t nowMs = millis();
  if (nowMs - lastSampleMs < Config::SAMPLE_PERIOD_MS) return;
  lastSampleMs = nowMs;
  controls.apply(greenhouse);
  serverControls();
  const ClimateSample raw = greenhouse.step();
  ++samples;
  monitor.onSample(raw, greenhouse.hourOfDay(), simMs());
}
