#include "CN105.h"
#include <driver/gpio.h>
#include <math.h>

namespace mitsu {

// ---------- name helpers (used by the web UI / JSON API) ----------

const char *modeName(uint8_t m) {
  switch (m) {
    case HEAT: return "heat";
    case DRY: return "dry";
    case COOL: return "cool";
    case FAN: return "fan";
    case AUTO: return "auto";
  }
  return "unknown";
}

const char *fanName(uint8_t f) {
  switch (f) {
    case FAN_AUTO: return "auto";
    case FAN_QUIET: return "quiet";
    case FAN_1: return "1";
    case FAN_2: return "2";
    case FAN_3: return "3";
    case FAN_4: return "4";
  }
  return "unknown";
}

const char *vaneName(uint8_t v) {
  switch (v) {
    case VANE_AUTO: return "auto";
    case VANE_1: return "1";
    case VANE_2: return "2";
    case VANE_3: return "3";
    case VANE_4: return "4";
    case VANE_5: return "5";
    case VANE_SWING: return "swing";
  }
  return "unknown";
}

bool parseMode(const String &s, uint8_t &out) {
  const uint8_t all[] = {HEAT, DRY, COOL, FAN, AUTO};
  for (uint8_t m : all)
    if (s.equalsIgnoreCase(modeName(m))) { out = m; return true; }
  return false;
}

bool parseFan(const String &s, uint8_t &out) {
  const uint8_t all[] = {FAN_AUTO, FAN_QUIET, FAN_1, FAN_2, FAN_3, FAN_4};
  for (uint8_t f : all)
    if (s.equalsIgnoreCase(fanName(f))) { out = f; return true; }
  return false;
}

bool parseVane(const String &s, uint8_t &out) {
  const uint8_t all[] = {VANE_AUTO, VANE_1, VANE_2, VANE_3, VANE_4, VANE_5, VANE_SWING};
  for (uint8_t v : all)
    if (s.equalsIgnoreCase(vaneName(v))) { out = v; return true; }
  return false;
}

// ---------- driver ----------

void CN105::begin(HardwareSerial &serial, int rxPin, int txPin) {
  _ser = &serial;
  _ser->begin(2400, SERIAL_8E1, rxPin, txPin);
  // CN105 TX is open-collector-ish on some units; a pull-up avoids "NOT CONNECTED".
  gpio_pullup_en((gpio_num_t)rxPin);
}

uint8_t CN105::checksum(const uint8_t *b, size_t n) {
  uint8_t sum = 0;
  for (size_t i = 0; i < n; i++) sum += b[i];
  return (uint8_t)(0xFC - sum);
}

void CN105::send(uint8_t *pkt, size_t n) {
  pkt[n - 1] = checksum(pkt, n - 1);
  _ser->write(pkt, n);
  _awaiting = true;
  _sentAt = millis();
  if (onPacket) onPacket("TX", pkt, n);
}

void CN105::sendConnect() {
  uint8_t pkt[8] = {0xFC, 0x5A, 0x01, 0x30, 0x02, 0xCA, 0x01, 0x00};
  _lastConnectTry = millis();
  send(pkt, sizeof(pkt));
}

void CN105::sendInfo(uint8_t code) {
  uint8_t pkt[PKT_LEN] = {0xFC, 0x42, 0x01, 0x30, 0x10, code};
  send(pkt, PKT_LEN);
}

void CN105::sendSet() {
  uint8_t pkt[PKT_LEN] = {0xFC, 0x41, 0x01, 0x30, 0x10, 0x01};
  uint8_t c1 = 0, c2 = 0;
  if (_pending & P_POWER) { pkt[8] = _state.power ? 1 : 0; c1 |= 0x01; }
  if (_pending & P_MODE)  { pkt[9] = _state.mode;          c1 |= 0x02; }
  if (_pending & P_TEMP) {
    float t = constrain(_state.setpoint, 16.0f, 31.0f);
    if (_halfDegree) pkt[19] = (uint8_t)(roundf(t * 2) + 128);
    else             pkt[10] = (uint8_t)(31 - (int)roundf(t));
    c1 |= 0x04;
  }
  if (_pending & P_FAN)  { pkt[11] = _state.fan;      c1 |= 0x08; }
  if (_pending & P_VANE) { pkt[12] = _state.vane;     c1 |= 0x10; }
  if (_pending & P_WIDE) { pkt[18] = _state.wideVane; c2 |= 0x01; }
  pkt[6] = c1;
  pkt[7] = c2;
  _pending = 0;
  _lastSet = millis();
  send(pkt, PKT_LEN);
}

void CN105::sendRemoteTemp() {
  uint8_t pkt[PKT_LEN] = {0xFC, 0x41, 0x01, 0x30, 0x10, 0x07};
  if (!isnan(_remoteTemp) && _remoteTemp > 0) {
    float t = roundf(_remoteTemp * 2) / 2;
    pkt[6] = 0x01;
    pkt[7] = (uint8_t)(3 + (t - 10) * 2);
    pkt[8] = (uint8_t)(t * 2 + 128);
  } else {
    pkt[6] = 0x00;
    pkt[8] = 0x80;
  }
  _remotePending = false;
  send(pkt, PKT_LEN);
}

void CN105::markChanged(uint8_t flag) {
  _pending |= flag;
  _lastChange = millis();
  touch();
}

void CN105::setPower(bool on) {
  if (_state.power == on && !(_pending & P_POWER)) return;
  _state.power = on;
  markChanged(P_POWER);
}

void CN105::setMode(uint8_t mode) {
  if (_state.mode == mode && !(_pending & P_MODE)) return;
  _state.mode = mode;
  markChanged(P_MODE);
}

void CN105::setSetpoint(float c) {
  c = constrain(_halfDegree ? roundf(c * 2) / 2 : roundf(c), 16.0f, 31.0f);
  if (_state.setpoint == c && !(_pending & P_TEMP)) return;
  _state.setpoint = c;
  markChanged(P_TEMP);
}

void CN105::setFan(uint8_t fan) {
  if (_state.fan == fan && !(_pending & P_FAN)) return;
  _state.fan = fan;
  markChanged(P_FAN);
}

void CN105::setVane(uint8_t vane) {
  if (_state.vane == vane && !(_pending & P_VANE)) return;
  _state.vane = vane;
  markChanged(P_VANE);
}

void CN105::setWideVane(uint8_t wv) {
  if (_state.wideVane == wv && !(_pending & P_WIDE)) return;
  _state.wideVane = wv;
  markChanged(P_WIDE);
}

void CN105::setRemoteTemperature(float c) {
  _remoteTemp = c;
  _remotePending = true;
}

void CN105::readBytes() {
  while (_ser->available()) {
    uint8_t b = _ser->read();
    if (_rxLen == 0 && b != 0xFC) continue;  // hunt for start byte
    _rx[_rxLen++] = b;
    if (_rxLen >= 5) {
      size_t dataLen = _rx[4];
      size_t total = 5 + dataLen + 1;
      if (_rx[2] != 0x01 || _rx[3] != 0x30 || total > sizeof(_rx)) {  // bad header, resync
        _rxErrors++;
        _rxLen = 0;
        continue;
      }
      if (_rxLen == total) {
        if (checksum(_rx, total - 1) == _rx[total - 1]) {
          _rxCount++;
          if (onPacket) onPacket("RX", _rx, total);
          handlePacket(_rx, total);
        } else {
          _rxErrors++;
        }
        _rxLen = 0;
      }
    }
  }
}

void CN105::handlePacket(const uint8_t *p, size_t n) {
  _lastRx = millis();
  _awaiting = false;
  const uint8_t type = p[1];
  const uint8_t *d = p + 5;

  if (type == 0x7A) {  // connect ack
    if (!_connected) { _connected = true; touch(); }
    return;
  }
  if (type == 0x61) return;  // set ack
  if (type != 0x62) return;  // info reply only below

  bool changed = false;
  switch (d[0]) {
    case 0x02: {  // settings
      // Right after we send a command the unit may still report the old
      // values; ignore settings for a moment so the UI doesn't flicker back.
      if (_pending || millis() - _lastSet < SET_GRACE_MS) break;
      bool power = d[3] != 0;
      bool isee = d[4] > 0x08;
      uint8_t mode = isee ? d[4] - 0x08 : d[4];
      float sp;
      if (d[11] != 0) { sp = (d[11] - 128) / 2.0f; _halfDegree = true; }
      else            { sp = 31 - (d[5] & 0x0F); }
      State &s = _state;
      changed = s.power != power || s.mode != mode || s.setpoint != sp || s.fan != d[6] ||
                s.vane != d[7] || s.wideVane != (d[10] & 0x0F) || s.iSee != isee;
      s.power = power; s.mode = mode; s.setpoint = sp; s.fan = d[6];
      s.vane = d[7]; s.wideVane = d[10] & 0x0F; s.iSee = isee;
      break;
    }
    case 0x03: {  // room temperature
      float t = d[6] != 0 ? (d[6] - 128) / 2.0f : 10 + d[3];
      changed = _state.roomTemp != t;
      _state.roomTemp = t;
      break;
    }
    case 0x06: {  // operating status
      bool op = d[4] != 0;
      changed = _state.operating != op || _state.compressorHz != d[3];
      _state.operating = op;
      _state.compressorHz = d[3];
      break;
    }
  }
  if (changed) touch();
}

void CN105::loop() {
  if (!_ser) return;
  readBytes();
  const uint32_t now = millis();

  if (_awaiting && now - _sentAt > REPLY_TIMEOUT_MS) _awaiting = false;  // give up on reply

  if (_connected && now - _lastRx > LINK_TIMEOUT_MS) {
    _connected = false;
    touch();
  }

  if (_awaiting) return;  // one request in flight at a time

  if (!_connected) {
    if (now - _lastConnectTry > CONNECT_RETRY_MS) sendConnect();
    return;
  }

  if (now - _sentAt < POLL_GAP_MS) return;

  if (_pending && now - _lastChange > DEBOUNCE_MS) { sendSet(); return; }
  if (_remotePending) { sendRemoteTemp(); return; }

  static const uint8_t polls[] = {0x02, 0x03, 0x06};
  sendInfo(polls[_pollIdx]);
  _pollIdx = (_pollIdx + 1) % sizeof(polls);
}

}  // namespace mitsu
