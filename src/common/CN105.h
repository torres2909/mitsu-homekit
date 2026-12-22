// CN105.h — non-blocking driver for the Mitsubishi Electric CN105 serial protocol.
//
// Protocol notes (reverse-engineered by the community, see SwiCago/HeatPump):
//   * 2400 baud, 8 data bits, EVEN parity, 1 stop bit, 5 V TTL.
//   * Packet = 0xFC, type, 0x01, 0x30, dataLen, data[dataLen], checksum
//     checksum = (0xFC - sum(all previous bytes)) & 0xFF
//   * type 0x5A = connect, 0x7A = connect ack
//          0x41 = set,     0x61 = set ack
//          0x42 = info request, 0x62 = info reply
#pragma once
#include <Arduino.h>
#include <functional>

namespace mitsu {

enum Mode : uint8_t { HEAT = 0x01, DRY = 0x02, COOL = 0x03, FAN = 0x07, AUTO = 0x08 };
enum Fan : uint8_t { FAN_AUTO = 0x00, FAN_QUIET = 0x01, FAN_1 = 0x02, FAN_2 = 0x03, FAN_3 = 0x05, FAN_4 = 0x06 };
enum Vane : uint8_t { VANE_AUTO = 0x00, VANE_1 = 0x01, VANE_2 = 0x02, VANE_3 = 0x03, VANE_4 = 0x04, VANE_5 = 0x05, VANE_SWING = 0x07 };

struct State {
  bool    power = false;
  uint8_t mode = COOL;
  float   setpoint = 24.0f;      // °C
  uint8_t fan = FAN_AUTO;
  uint8_t vane = VANE_AUTO;
  uint8_t wideVane = 0x03;       // 0x03 = centre
  float   roomTemp = NAN;        // °C, NAN until first reading
  bool    operating = false;     // compressor actively running
  uint8_t compressorHz = 0;
  bool    iSee = false;
};

const char *modeName(uint8_t m);
const char *fanName(uint8_t f);
const char *vaneName(uint8_t v);
bool parseMode(const String &s, uint8_t &out);
bool parseFan(const String &s, uint8_t &out);
bool parseVane(const String &s, uint8_t &out);

class CN105 {
 public:
  void begin(HardwareSerial &serial, int rxPin, int txPin);
  void loop();  // call often

  bool connected() const { return _connected; }
  const State &state() const { return _state; }
  uint32_t version() const { return _version; }   // bumps on every state change
  uint32_t rxPackets() const { return _rxCount; }
  uint32_t rxErrors() const { return _rxErrors; }

  // Setters are optimistic: the local state changes at once and the
  // command is sent after a short debounce, so HomeKit sliders feel snappy.
  void setPower(bool on);
  void setMode(uint8_t mode);
  void setSetpoint(float c);
  void setFan(uint8_t fan);
  void setVane(uint8_t vane);
  void setWideVane(uint8_t wv);

  // Optional: feed an external room temperature (°C). NAN reverts to the unit's own sensor.
  void setRemoteTemperature(float c);

  // Raw packet logging hook (direction "TX"/"RX").
  std::function<void(const char *dir, const uint8_t *p, size_t n)> onPacket;

 private:
  static constexpr size_t PKT_LEN = 22;
  static constexpr uint32_t CONNECT_RETRY_MS = 2000;
  static constexpr uint32_t REPLY_TIMEOUT_MS = 1000;
  static constexpr uint32_t POLL_GAP_MS = 400;        // gap between info requests
  static constexpr uint32_t DEBOUNCE_MS = 300;        // collect slider changes
  static constexpr uint32_t SET_GRACE_MS = 5000;      // ignore stale settings after a set
  static constexpr uint32_t LINK_TIMEOUT_MS = 30000;  // no reply => disconnected

  enum Pending : uint8_t { P_POWER = 0x01, P_MODE = 0x02, P_TEMP = 0x04, P_FAN = 0x08, P_VANE = 0x10, P_WIDE = 0x20 };

  HardwareSerial *_ser = nullptr;
  State _state;
  uint32_t _version = 1;
  bool _connected = false;
  bool _halfDegree = false;  // unit reports/accepts 0.5 °C setpoints

  uint8_t _pending = 0;
  uint32_t _lastChange = 0;
  uint32_t _lastSet = 0;
  bool _remotePending = false;
  float _remoteTemp = NAN;

  bool _awaiting = false;
  uint32_t _sentAt = 0;
  uint32_t _lastRx = 0;
  uint32_t _lastConnectTry = 0;
  uint8_t _pollIdx = 0;

  uint8_t _rx[40];
  size_t _rxLen = 0;
  uint32_t _rxCount = 0, _rxErrors = 0;

  void touch() { _version++; }
  static uint8_t checksum(const uint8_t *b, size_t n);
  void send(uint8_t *pkt, size_t n);
  void sendConnect();
  void sendInfo(uint8_t code);
  void sendSet();
  void sendRemoteTemp();
  void readBytes();
  void handlePacket(const uint8_t *p, size_t n);
  void markChanged(uint8_t flag);
};

}  // namespace mitsu
