#include "../../src/common/CN105.h"
#include <cassert>
#include <cstdio>
using namespace mitsu;
static uint32_t now_ms = 0;
uint32_t millis() { return now_ms; }
static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static uint8_t cks(const std::vector<uint8_t> &p, size_t n) { uint8_t s = 0; for (size_t i = 0; i < n; i++) s += p[i]; return 0xFC - s; }
static void reply(HardwareSerial &s, uint8_t type, std::vector<uint8_t> data) {
  std::vector<uint8_t> p = {0xFC, type, 0x01, 0x30, (uint8_t)data.size()};
  p.insert(p.end(), data.begin(), data.end());
  p.push_back(cks(p, p.size()));
  for (auto b : p) s.in.push_back(b);
}
static void run(CN105 &hp, uint32_t ms) { for (uint32_t i = 0; i < ms; i += 10) { now_ms += 10; hp.loop(); } }

int main() {
  HardwareSerial ser; CN105 hp;
  hp.begin(ser, 2, 1);
  now_ms = 5000; hp.loop();
  // 1. connect packet must match the known-good bytes
  CHECK(ser.out.size() == 1);
  std::vector<uint8_t> connect = {0xFC, 0x5A, 0x01, 0x30, 0x02, 0xCA, 0x01, 0xA8};
  CHECK(ser.out[0] == connect);
  CHECK(!hp.connected());
  reply(ser, 0x7A, {0x00, 0x00}); hp.loop();
  CHECK(hp.connected());

  // 2. polling sends 22-byte info requests with valid checksums
  ser.out.clear(); run(hp, 500);
  CHECK(ser.out.size() == 1 && ser.out[0].size() == 22 && ser.out[0][1] == 0x42 && ser.out[0][5] == 0x02);
  CHECK(ser.out[0][21] == cks(ser.out[0], 21));

  // 3. settings reply: power on, COOL, 23.5 °C (half-degree), fan 2, vane swing
  std::vector<uint8_t> d(16, 0);
  d[0] = 0x02; d[3] = 1; d[4] = 0x03; d[5] = 31 - 23; d[6] = FAN_2; d[7] = VANE_SWING; d[10] = 0x03; d[11] = (uint8_t)(23.5 * 2 + 128);
  reply(ser, 0x62, d); hp.loop();
  CHECK(hp.state().power && hp.state().mode == COOL && hp.state().setpoint == 23.5f);
  CHECK(hp.state().fan == FAN_2 && hp.state().vane == VANE_SWING);

  // 4. room temp + status
  run(hp, 500); std::vector<uint8_t> r(16, 0); r[0] = 0x03; r[3] = 12; r[6] = (uint8_t)(22.5 * 2 + 128);
  reply(ser, 0x62, r); hp.loop();
  CHECK(hp.state().roomTemp == 22.5f);
  run(hp, 500); std::vector<uint8_t> st(16, 0); st[0] = 0x06; st[3] = 42; st[4] = 1;
  reply(ser, 0x62, st); hp.loop();
  CHECK(hp.state().operating && hp.state().compressorHz == 42);

  // 5. debounced set: two quick changes -> one packet with both flags
  run(hp, 1100);  // let any outstanding request time out
  ser.out.clear();
  hp.setSetpoint(25.0f); hp.setMode(HEAT);
  CHECK(hp.state().setpoint == 25.0f && hp.state().mode == HEAT);  // optimistic
  run(hp, 1200);
  std::vector<uint8_t> setPkt;
  for (auto &p : ser.out) if (p[1] == 0x41) setPkt = p;
  CHECK(setPkt.size() == 22);
  if (setPkt.size() == 22) {
    CHECK(setPkt[5] == 0x01 && setPkt[6] == (0x02 | 0x04) && setPkt[7] == 0);
    CHECK(setPkt[9] == HEAT);
    CHECK(setPkt[19] == (uint8_t)(25 * 2 + 128));  // half-degree unit -> byte 19
    CHECK(setPkt[21] == cks(setPkt, 21));
  }
  int sets = 0; for (auto &p : ser.out) if (p[1] == 0x41) sets++;
  CHECK(sets == 1);

  // 6. stale settings right after a set are ignored (no flicker back to COOL)
  reply(ser, 0x61, std::vector<uint8_t>(16, 0)); hp.loop();
  reply(ser, 0x62, d); hp.loop();
  CHECK(hp.state().mode == HEAT);
  run(hp, 6000);
  reply(ser, 0x62, d); hp.loop();
  CHECK(hp.state().mode == COOL);  // after grace period the unit's report wins

  // 7. corrupt checksum is rejected, parser resyncs on next good packet
  uint32_t errs = hp.rxErrors();
  ser.in.push_back(0x00); ser.in.push_back(0x11);  // garbage
  std::vector<uint8_t> bad = {0xFC, 0x62, 0x01, 0x30, 0x02, 0x03, 0x00, 0x00};
  for (auto b : bad) ser.in.push_back(b);
  hp.loop();
  CHECK(hp.rxErrors() == errs + 1);
  r[6] = (uint8_t)(21 * 2 + 128); reply(ser, 0x62, r); hp.loop();
  CHECK(hp.state().roomTemp == 21.0f);

  // 8. remote temperature packet encoding
  run(hp, 1100); ser.out.clear();
  hp.setRemoteTemperature(21.5f); run(hp, 1500);
  std::vector<uint8_t> rt; for (auto &p : ser.out) if (p[1] == 0x41 && p[5] == 0x07) rt = p;
  CHECK(rt.size() == 22 && rt[6] == 1 && rt[7] == (uint8_t)(3 + (21.5 - 10) * 2) && rt[8] == (uint8_t)(21.5 * 2 + 128));

  // 9. link timeout -> disconnected, then reconnect attempts
  run(hp, 31000);
  CHECK(!hp.connected());

  printf(fails ? "%d FAILED\n" : "all CN105 tests passed\n", fails);
  return fails != 0;
}
