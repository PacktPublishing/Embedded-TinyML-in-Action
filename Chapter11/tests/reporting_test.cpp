// Host tests for the Chapter 11 reporting code.
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "Arduino.h"
#include "duty_cycle.h"
#include "event_reporter.h"
#include "lora_airtime.h"
#include "radio_link.h"
#include "report_codec.h"
#include "uplink_queue.h"

namespace host {
uint32_t nowMs = 0;
int pins[64] = {};
uint32_t cpuMhz = 240;
}  // namespace host
HostSerial Serial;
HostEsp ESP;

namespace {
int failures = 0;
void expect(bool ok, const char *what) {
  std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what);
  if (!ok) ++failures;
}

// A link that acknowledges only when told to.
struct FakeLink : RadioLink {
  bool up = true;
  int sends = 0;
  const char *name() const override { return "fake"; }
  size_t maxPayload() const override { return 51; }
  bool ready(uint32_t) const override { return true; }
  TxResult send(const uint8_t *, size_t, bool confirmed,
                uint32_t) override {
    ++sends;
    TxResult r;
    r.sent = true;
    r.acknowledged = confirmed && up;
    return r;
  }
};
}  // namespace

int main() {
  // Semtech's formula: 13 bytes at SF9 is 28 payload symbols
  // and 164.864 ms; SF12 uses low data rate optimisation.
  expect(loraTimeOnAirUs(13, 9) == 164864, "airtime SF9 13 B");
  expect(loraTimeOnAirUs(21, 12) == 1482752, "airtime SF12 21 B");
  expect(loraMaxPayload(12) == 51 && loraMaxPayload(9) == 115,
         "EU868 payload limits");

  ReportCodec::Event e, d;
  e.type = ReportCodec::ALARM_RAISED;
  e.flags = ReportCodec::AUTOENCODER | ReportCodec::ALARM_ACTIVE;
  e.sequence = 7;
  e.minutes = 835;
  e.tMeanC = 25.2f;
  e.rhMeanPct = 63.4f;
  e.scoreRatio = 2.04f;
  uint8_t buf[8];
  expect(ReportCodec::encodeEvent(e, buf) == 8, "event is 8 B");
  // The same bytes tests/test_decode_frame.py decodes.
  const uint8_t expected[8] = {0x16, 0x07, 0x03, 0x43,
                               0x09, 0xD8, 0x7F, 0x41};
  bool same = true;
  for (int i = 0; i < 8; ++i) same = same && buf[i] == expected[i];
  expect(same, "event bytes match the decoder test");
  expect(ReportCodec::decodeEvent(buf, 8, d) &&
             d.type == e.type && d.flags == e.flags &&
             d.sequence == 7 && d.minutes == 835 &&
             std::fabs(d.tMeanC - 25.2f) < 0.006f &&
             std::fabs(d.rhMeanPct - 63.5f) < 0.01f &&
             std::fabs(d.scoreRatio - 2.03125f) < 1e-6f,
         "event round trip within its resolution");

  EventReporter::Settings s;
  EventReporter rep(s);
  EventReporter::Window w;
  ReportCodec::Event f;
  bool confirmed = false;
  w.timeS = 0;
  expect(!rep.update(w, f, confirmed), "quiet when normal");
  w.timeS = 300;
  w.autoencoderConfirmed = true;
  expect(rep.update(w, f, confirmed) && confirmed &&
             f.type == ReportCodec::ALARM_RAISED,
         "alarm raised, confirmed");
  w.timeS = 600;
  expect(!rep.update(w, f, confirmed), "no repeat during alarm");
  w.timeS = 300 + 1800;
  expect(rep.update(w, f, confirmed) && !confirmed &&
             f.type == ReportCodec::STATUS,
         "status after 30 minutes of alarm");
  w.timeS = 2400;
  w.autoencoderConfirmed = false;
  expect(rep.update(w, f, confirmed) && confirmed &&
             f.type == ReportCodec::ALARM_CLEARED,
         "alarm cleared, confirmed");
  w.timeS = 2400 + 6 * 3600 - 300;
  expect(!rep.update(w, f, confirmed), "quiet before heartbeat");
  w.timeS = 2400 + 6 * 3600;
  expect(rep.update(w, f, confirmed) &&
             f.type == ReportCodec::STATUS,
         "heartbeat after 6 quiet hours");

  DutyCycleLimiter duty(0.01f);
  duty.record(0, 185);
  expect(!duty.canSend(18499) && duty.canSend(18500),
         "1% duty cycle: 185 ms on air, 18.3 s off");

  FakeLink link;
  link.up = false;
  UplinkQueue q;
  q.push(buf, 8, true);
  q.service(link, 0);
  q.service(link, 30000);  // too early: waits 60 s
  expect(link.sends == 1, "retry waits for the backoff");
  q.service(link, 60000);
  link.up = true;
  q.service(link, 180000);
  expect(q.size() == 0 && q.failed() == 0 && link.sends == 3,
         "alarm delivered on the third attempt");
  for (int i = 0; i < 8; ++i) q.push(buf, 8, i == 0);
  q.push(buf, 8, true);
  expect(q.size() == 8 && q.dropped() == 1,
         "full queue drops a status, keeps alarms");

  VirtualBleLink ble;
  ble.send(buf, 8, false, 0);
  size_t n = 0;
  const uint8_t *adv = ble.advertisingData(n);
  expect(n == 15 && adv[4] == 0xFF && adv[7] == buf[0],
         "BLE advertisement carries the frame");

  // Downlink commands: delivered only after an uplink, then
  // applied to the reporter.
  VirtualLoRaLink lora(9);
  const uint8_t cmd[2] = {ReportCodec::SET_HEARTBEAT_HOURS, 1};
  lora.queueDownlink(cmd, 2);
  uint8_t rx[8];
  expect(lora.receive(rx, sizeof(rx)) == 0,
         "no downlink before an uplink");
  lora.send(buf, 8, false, 0);
  const size_t got = lora.receive(rx, sizeof(rx));
  ReportCodec::Command c;
  expect(got == 2 && ReportCodec::decodeCommand(rx, got, c) &&
             c.value == 1,
         "downlink arrives after the uplink");
  EventReporter quiet(s);
  EventReporter::Window qw;
  qw.timeS = 0;
  quiet.update(qw, f, confirmed);
  quiet.apply(c);
  qw.timeS = 3600;
  expect(quiet.update(qw, f, confirmed) &&
             quiet.settings().heartbeatIntervalS == 3600,
         "command shortens the heartbeat to 1 hour");

  std::printf(failures ? "FAILED\n" : "ALL PASSED\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
