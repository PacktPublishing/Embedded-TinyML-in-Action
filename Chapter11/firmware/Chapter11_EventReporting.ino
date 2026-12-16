// Chapter 11: Integrating TinyML with low-power communication
// protocols.
//
// Runs the Chapter 5 greenhouse monitor and reports its alarms
// over a simulated LoRaWAN link. An alarm is sent when it
// starts and when it clears, a status every 30 minutes while it
// lasts, and a heartbeat every 6 hours. Frames use an 8-byte
// binary format, obey the EU868 1% duty cycle, and alarms are
// retried, with growing gaps, until acknowledged. The same
// frame is also shown as a BLE advertisement.

#include <Arduino.h>
#include <Chirale_TensorFlowLite.h>

#include "autoencoder_runner.h"
#include "config.h"
#include "detector_params.h"
#include "detectors.h"
#include "event_reporter.h"
#include "greenhouse_sim.h"
#include "lora_airtime.h"
#include "model_data.h"
#include "radio_link.h"
#include "report_codec.h"
#include "sample_cleaner.h"
#include "sim_controls.h"
#include "uplink_queue.h"
#include "window_features.h"

alignas(16) uint8_t arena[Config::ARENA_BYTES];
GreenhouseSim greenhouse(Config::SIMULATION_SEED,
                         Config::START_HOUR);
SimControls controls;
SampleCleaner cleaner;
WindowFeatureExtractor extractor;
RangeDetector rangeDetector;
AutoencoderRunner autoencoder;
Confirmation rangeConfirm(Config::CONFIRMATION_WINDOWS);
Confirmation aeConfirm(Config::CONFIRMATION_WINDOWS);

EventReporter reporter{EventReporter::Settings{}};
VirtualLoRaLink lora(Config::SPREADING_FACTOR);
VirtualBleLink ble;
UplinkQueue queue;

bool modelReady = false;
uint32_t samples = 0;
uint32_t lastSampleMs = 0;
uint32_t windowsThisHour = 0;
uint32_t framesThisHour = 0;
uint32_t windowsTotal = 0;
uint32_t framesTotal = 0;

const ModelSpec GREENHOUSE_INT8 = {
    "INT8 autoencoder",
    ModelData::AUTOENCODER_INT8,
    ModelData::AUTOENCODER_INT8_LEN,
    true,
    ModelData::INPUT_SCALE,
    ModelData::INPUT_ZERO_POINT,
    ModelData::OUTPUT_SCALE,
    ModelData::OUTPUT_ZERO_POINT,
};

uint32_t simMs() { return samples * Config::SIM_MS_PER_SAMPLE; }

void printClock() {
  const uint32_t minute = greenhouse.minuteOfDay();
  Serial.printf("%02u:%02u", static_cast<unsigned>(minute / 60),
                static_cast<unsigned>(minute % 60));
}

// Airtime of the frames this chapter compares, at each
// spreading factor.
void printAirtimeTable() {
  const size_t sizes[] = {ReportCodec::EVENT_BYTES,
                          ReportCodec::SUMMARY_BYTES,
                          ReportCodec::FEATURE_BYTES, 140};
  Serial.println("Payload  SF7     SF9     SF12    (ms)");
  for (size_t bytes : sizes) {
    Serial.printf("%3u B   ", static_cast<unsigned>(bytes));
    for (uint8_t sf : {7, 9, 12}) {
      if (bytes > loraMaxPayload(sf)) {
        Serial.print("too big ");
        continue;
      }
      Serial.printf(
          "%-7lu ",
          static_cast<unsigned long>(
              loraTimeOnAirUs(bytes + LORAWAN_OVERHEAD_BYTES,
                              sf) / 1000));
    }
    Serial.println();
  }
}

void report(const FeatureVector &f, float score, bool rangeOk,
            bool aeOk) {
  EventReporter::Window w;
  w.timeS = simMs() / 1000;
  w.rangeConfirmed = rangeOk;
  w.autoencoderConfirmed = aeOk;
  w.tMeanC = f.values[T_MEAN];
  w.rhMeanPct = f.values[RH_MEAN];
  w.scoreRatio = score / DetectorParams::AE_THRESHOLD;
  ReportCodec::Event frame;
  bool confirmed = false;
  if (!reporter.update(w, frame, confirmed)) return;

  uint8_t payload[ReportCodec::EVENT_BYTES];
  const size_t n = ReportCodec::encodeEvent(frame, payload);
  queue.push(payload, n, confirmed);
  ++framesThisHour;
  ++framesTotal;
  printClock();
  Serial.printf(" %s, seq %u, queue %u\n",
                frame.type == ReportCodec::ALARM_RAISED
                    ? "ALARM RAISED"
                : frame.type == ReportCodec::ALARM_CLEARED
                    ? "ALARM CLEARED"
                    : "STATUS",
                frame.sequence,
                static_cast<unsigned>(queue.size()));
  ble.send(payload, n, false, simMs());
}

// Applies a command the server sent after the last uplink.
void handleDownlink() {
  uint8_t data[8];
  const size_t n = lora.receive(data, sizeof(data));
  ReportCodec::Command c;
  if (n == 0 || !ReportCodec::decodeCommand(data, n, c)) return;
  reporter.apply(c);
  printClock();
  Serial.printf(" COMMAND: %s now %u %s\n",
                c.type == ReportCodec::SET_HEARTBEAT_HOURS
                    ? "heartbeat"
                    : "status interval",
                c.value,
                c.type == ReportCodec::SET_HEARTBEAT_HOURS
                    ? "h"
                    : "min");
}

void scoreWindow(const FeatureVector &f) {
  float x[FeatureVector::SIZE];
  standardise(f, x);
  const bool range = rangeDetector.flag(f);
  const ScoreResult ae = autoencoder.score(x);
  const bool flagged =
      ae.valid && ae.score > DetectorParams::AE_THRESHOLD;
  const bool rangeOk = rangeConfirm.update(range);
  const bool aeOk = aeConfirm.update(flagged);
  ++windowsThisHour;
  ++windowsTotal;
  report(f, ae.score, rangeOk, aeOk);
  if (windowsThisHour == 12) {
    printClock();
    Serial.printf(
        " hour: 12 windows, frames %lu; total windows %lu, "
        "frames %lu\n",
        static_cast<unsigned long>(framesThisHour),
        static_cast<unsigned long>(windowsTotal),
        static_cast<unsigned long>(framesTotal));
    windowsThisHour = 0;
    framesThisHour = 0;
  }
}

void setup() {
  Serial.begin(Config::SERIAL_BAUD);
  delay(200);
  controls.begin();
  pinMode(Config::PIN_LINK_DOWN, INPUT_PULLDOWN);
  pinMode(Config::PIN_SERVER_COMMAND, INPUT_PULLDOWN);
  modelReady = autoencoder.begin(GREENHOUSE_INT8, arena,
                                 sizeof(arena));
  Serial.println("Chapter 11 event reporting ready.");
  printAirtimeTable();
  Serial.printf("LoRaWAN SF%u, up to %u B per frame, 1%% duty "
                "cycle\n",
                Config::SPREADING_FACTOR,
                static_cast<unsigned>(lora.maxPayload()));
  Serial.println(modelReady ? "Greenhouse monitor running."
                            : "Greenhouse model not deployed.");
}

void loop() {
  const uint32_t nowMs = millis();
  if (nowMs - lastSampleMs < Config::SAMPLE_PERIOD_MS) return;
  lastSampleMs = nowMs;
  controls.apply(greenhouse);
  lora.setLinkUp(digitalRead(Config::PIN_LINK_DOWN) == LOW);
  const ClimateSample raw = greenhouse.step();
  ++samples;
  if (digitalRead(Config::PIN_SERVER_COMMAND) == HIGH) {
    const uint8_t hourly[2] = {
        ReportCodec::SET_HEARTBEAT_HOURS, 1};
    lora.queueDownlink(hourly, sizeof(hourly));
  }
  queue.service(lora, simMs());
  handleDownlink();
  const CleanSample clean =
      cleaner.clean(raw.temperatureC, raw.humidityPct);
  if (!cleaner.hasReference()) return;
  if (!extractor.push(clean)) return;
  FeatureVector features;
  extractor.features(greenhouse.hourOfDay(), features);
  if (modelReady) scoreWindow(features);
}
