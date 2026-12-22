// Kenny's Home — Matter controller for Mitsubishi Electric aircons (Google Home,
// and any other Matter app). Hardware: M5Stack NanoC6 on the indoor unit's CN105 port.
//
// Matter endpoints:
//   1 Thermostat   Off / Heat / Cool / Auto, setpoint, room temperature
//   2 Fan          Auto / speed (Quiet, 1-4); turning the fan off turns the unit off
//   3 On/Off       "Dry Mode"
//   4 On/Off       "Fan Only"
//   5 On/Off       "Swing"
//
// Commissioning (adding to Google Home) is done over Bluetooth; the phone hands
// over the Wi-Fi credentials, so there is no setup access point.
#include <Matter.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <mdns.h>
#include "Brand.h"
#include "CN105.h"
#include "Config.h"
#include "Platform.h"
#include "WebUI.h"

using namespace mitsu;

CN105 hp;

static MatterThermostat thermostat;
static MatterFan fan;
static MatterOnOffPlugin dryPlug, fanOnlyPlug, swingPlug;

static char hostName[24] = "";
static String qrPayload;
static String manualCode, manualDisplay;
static bool mdnsAdded = false;

// AUTO mode in Matter needs heating < cooling by >= 2.5 °C; the Mitsubishi unit has
// one setpoint, so we show it as setpoint ± AUTO_HALF_BAND.
static constexpr float AUTO_HALF_BAND = 1.5f;

// ---------------------------------------------------------------------------
// Commands from Matter callbacks (Matter task) are queued and applied in loop().
enum CmdType : uint8_t { C_POWER, C_MODE, C_SETPOINT, C_FAN, C_VANE };
struct Cmd {
  CmdType type;
  float value;
};
static QueueHandle_t cmdQueue;
static void post(CmdType t, float v) {
  Cmd c{t, v};
  xQueueSend(cmdQueue, &c, 0);
}

static void applyCommands() {
  Cmd c;
  while (xQueueReceive(cmdQueue, &c, 0) == pdTRUE) {
    switch (c.type) {
      case C_POWER: hp.setPower(c.value != 0); break;
      case C_MODE: hp.setMode((uint8_t)c.value); break;
      case C_SETPOINT: hp.setSetpoint(c.value); break;
      case C_FAN: hp.setFan((uint8_t)c.value); break;
      case C_VANE: hp.setVane((uint8_t)c.value); break;
    }
  }
}

// ---------------------------------------------------------------------------
// Mapping helpers

static MatterThermostat::ThermostatMode_t toMatterMode(const State &s) {
  if (!s.power) return MatterThermostat::THERMOSTAT_MODE_OFF;
  switch (s.mode) {
    case HEAT: return MatterThermostat::THERMOSTAT_MODE_HEAT;
    case COOL: return MatterThermostat::THERMOSTAT_MODE_COOL;
    case AUTO: return MatterThermostat::THERMOSTAT_MODE_AUTO;
    case DRY: return MatterThermostat::THERMOSTAT_MODE_DRY;
    case FAN: return MatterThermostat::THERMOSTAT_MODE_FAN_ONLY;
  }
  return MatterThermostat::THERMOSTAT_MODE_OFF;
}

static uint8_t fanToPercent(uint8_t f) {
  switch (f) {
    case FAN_QUIET: return 20;
    case FAN_1: return 40;
    case FAN_2: return 60;
    case FAN_3: return 80;
    case FAN_4: return 100;
  }
  return 50;  // auto
}

static uint8_t percentToFan(uint8_t p) {
  if (p <= 20) return FAN_QUIET;
  if (p <= 40) return FAN_1;
  if (p <= 60) return FAN_2;
  if (p <= 80) return FAN_3;
  return FAN_4;
}

static MatterFan::FanMode_t fanToMatterMode(uint8_t f) {
  switch (f) {
    case FAN_AUTO: return MatterFan::FAN_MODE_AUTO;
    case FAN_QUIET:
    case FAN_1: return MatterFan::FAN_MODE_LOW;
    case FAN_2: return MatterFan::FAN_MODE_MEDIUM;
  }
  return MatterFan::FAN_MODE_HIGH;
}

// ---------------------------------------------------------------------------
// Matter -> aircon

static void setupCallbacks() {
  thermostat.onChangeMode([](MatterThermostat::ThermostatMode_t m) {
    switch (m) {
      case MatterThermostat::THERMOSTAT_MODE_OFF: post(C_POWER, 0); return true;
      case MatterThermostat::THERMOSTAT_MODE_HEAT: post(C_MODE, HEAT); break;
      case MatterThermostat::THERMOSTAT_MODE_COOL: post(C_MODE, COOL); break;
      case MatterThermostat::THERMOSTAT_MODE_AUTO: post(C_MODE, AUTO); break;
      case MatterThermostat::THERMOSTAT_MODE_DRY: post(C_MODE, DRY); break;
      case MatterThermostat::THERMOSTAT_MODE_FAN_ONLY: post(C_MODE, FAN); break;
      default: return false;  // emergency heat, precooling, sleep: not supported
    }
    post(C_POWER, 1);
    return true;
  });
  thermostat.onChangeCoolingSetpoint([](double t) {
    auto m = thermostat.getMode();
    if (m == MatterThermostat::THERMOSTAT_MODE_AUTO) post(C_SETPOINT, t - AUTO_HALF_BAND);
    else if (m != MatterThermostat::THERMOSTAT_MODE_HEAT) post(C_SETPOINT, t);
    return true;
  });
  thermostat.onChangeHeatingSetpoint([](double t) {
    auto m = thermostat.getMode();
    if (m == MatterThermostat::THERMOSTAT_MODE_AUTO) post(C_SETPOINT, t + AUTO_HALF_BAND);
    else if (m == MatterThermostat::THERMOSTAT_MODE_HEAT) post(C_SETPOINT, t);
    return true;
  });

  fan.onChangeMode([](MatterFan::FanMode_t m) {
    switch (m) {
      case MatterFan::FAN_MODE_OFF: post(C_POWER, 0); return true;
      case MatterFan::FAN_MODE_AUTO: post(C_FAN, FAN_AUTO); break;
      case MatterFan::FAN_MODE_LOW: post(C_FAN, FAN_1); break;
      case MatterFan::FAN_MODE_MEDIUM: post(C_FAN, FAN_2); break;
      case MatterFan::FAN_MODE_HIGH: post(C_FAN, FAN_4); break;
      default: break;  // ON / SMART: keep the current speed
    }
    post(C_POWER, 1);
    return true;
  });
  fan.onChangeSpeedPercent([](uint8_t p) {
    if (p == 0) post(C_POWER, 0);
    else { post(C_FAN, percentToFan(p)); post(C_POWER, 1); }
    return true;
  });

  dryPlug.onChangeOnOff([](bool on) {
    if (on) { post(C_MODE, DRY); post(C_POWER, 1); }
    else if (hp.state().mode == DRY) post(C_POWER, 0);
    return true;
  });
  fanOnlyPlug.onChangeOnOff([](bool on) {
    if (on) { post(C_MODE, FAN); post(C_POWER, 1); }
    else if (hp.state().mode == FAN) post(C_POWER, 0);
    return true;
  });
  swingPlug.onChangeOnOff([](bool on) {
    post(C_VANE, on ? VANE_SWING : VANE_AUTO);
    return true;
  });
}

// ---------------------------------------------------------------------------
// aircon -> Matter

static void syncToMatter() {
  static uint32_t seen = 0;
  if (seen == hp.version()) return;
  seen = hp.version();
  const State &s = hp.state();

  // mode first: the setpoint rules depend on it
  auto mode = toMatterMode(s);
  if (thermostat.getMode() != mode) thermostat.setMode(mode);

  float sp = s.setpoint;
  if (mode == MatterThermostat::THERMOSTAT_MODE_AUTO) {
    float cool = min(sp + AUTO_HALF_BAND, 32.0f);
    float heat = min(cool - 2 * AUTO_HALF_BAND, 30.0f);
    if (fabs(thermostat.getCoolingSetpoint() - cool) > 0.05 || fabs(thermostat.getHeatingSetpoint() - heat) > 0.05)
      thermostat.setCoolingHeatingSetpoints(heat, cool);
  } else {
    float heat = constrain(sp, 7.0f, 30.0f), cool = constrain(sp, 16.0f, 32.0f);
    if (fabs(thermostat.getCoolingSetpoint() - cool) > 0.05 || fabs(thermostat.getHeatingSetpoint() - heat) > 0.05)
      thermostat.setCoolingHeatingSetpoints(heat, cool);
  }
  if (!isnan(s.roomTemp) && fabs(thermostat.getLocalTemperature() - s.roomTemp) > 0.05)
    thermostat.setLocalTemperature(s.roomTemp);

  if (!s.power) {
    if (fan.getMode() != MatterFan::FAN_MODE_OFF) fan.setMode(MatterFan::FAN_MODE_OFF);
  } else {
    auto fm = fanToMatterMode(s.fan);
    if (fan.getMode() != fm) fan.setMode(fm);
    if (s.fan != FAN_AUTO && fan.getSpeedPercent() != fanToPercent(s.fan)) fan.setSpeedPercent(fanToPercent(s.fan));
  }

  bool dry = s.power && s.mode == DRY, fo = s.power && s.mode == FAN, sw = s.vane == VANE_SWING;
  if (dryPlug.getOnOff() != dry) dryPlug.setOnOff(dry);
  if (fanOnlyPlug.getOnOff() != fo) fanOnlyPlug.setOnOff(fo);
  if (swingPlug.getOnOff() != sw) swingPlug.setOnOff(sw);
}

// ---------------------------------------------------------------------------
// Network helpers (Matter owns Wi-Fi, so read it through ESP-IDF directly)

static esp_netif_t *staNetif() { return esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"); }

static uint32_t staIp() {
  esp_netif_ip_info_t info{};
  esp_netif_t *n = staNetif();
  if (!n || esp_netif_get_ip_info(n, &info) != ESP_OK) return 0;
  return info.ip.addr;
}

static void networkTick() {
  uint32_t ip = staIp();
  if (!ip) return;
  webui::begin();  // no-op after the first call
  if (!mdnsAdded) {
    // Matter already runs the mDNS responder; add our name next to its records.
    mdns_ip_addr_t addr{};
    addr.addr.type = ESP_IPADDR_TYPE_V4;
    addr.addr.u_addr.ip4.addr = ip;
    if (mdns_delegate_hostname_add(hostName, &addr) == ESP_OK) {
      mdns_service_add_for_host(nullptr, "_http", "_tcp", hostName, 80, nullptr, 0);
      mdnsAdded = true;
      Serial.printf("Web UI: http://%s.local\n", hostName);
    }
  }
}

// ---------------------------------------------------------------------------
// Platform.h implementation for the shared web UI

namespace platform {
const char *brandName() { return DEVICE_BRAND; }
const char *ecosystem() { return "Google Home"; }
const char *pairingHint() {
  return "Google Home app \u2192 + \u2192 Device \u2192 Matter-enabled device, then scan this code.";
}
bool paired() { return Matter.isDeviceCommissioned(); }
const char *pairingCode() { return manualDisplay.c_str(); }
const char *pairingPayload() { return qrPayload.c_str(); }
const char *adminCode() { return manualCode.c_str(); }
NetInfo netInfo() {
  NetInfo n;
  n.hostname = hostName;
  uint32_t ip = staIp();
  n.ip = IPAddress(ip).toString();
  wifi_ap_record_t ap{};
  if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) {
    n.ssid = (const char *)ap.ssid;
    n.rssi = ap.rssi;
  }
  return n;
}
bool systemAction(const String &a) {
  if (a == "restart") ESP.restart();
  // In Matter the Wi-Fi credentials belong to the commissioning, so all three reset
  // actions decommission: the device forgets Google Home and Wi-Fi and waits to be added again.
  else if (a == "unpair" || a == "wifi-reset" || a == "factory-reset") Matter.decommission();
  else return false;
  return true;
}
}  // namespace platform

// ---------------------------------------------------------------------------
// Status LED and button

static void ledTick() {
  static uint32_t last = 0;
  static bool on = false;
  uint32_t now = millis();
  if (!Matter.isDeviceCommissioned()) {  // slow blue blink: waiting to be added
    if (now - last > 600) {
      last = now;
      on = !on;
      rgbLedWrite(PIN_RGB_LED, 0, 0, on ? 40 : 0);
    }
  } else if (on || last == 0) {  // commissioned: LED off
    on = false;
    last = 1;
    rgbLedWrite(PIN_RGB_LED, 0, 0, 0);
  }
}

static void buttonTick() {
  static uint32_t pressedAt = 0;
  if (digitalRead(PIN_BUTTON) == LOW) {
    if (!pressedAt) pressedAt = millis();
    if (millis() - pressedAt > DECOMMISSION_HOLD_MS) {
      Serial.println("Button held: factory reset (decommission)");
      rgbLedWrite(PIN_RGB_LED, 40, 0, 0);
      Matter.decommission();
      pressedAt = 0;
    }
  } else {
    pressedAt = 0;
  }
}

// ---------------------------------------------------------------------------

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  pinMode(PIN_RGB_POWER, OUTPUT);
  digitalWrite(PIN_RGB_POWER, HIGH);

  uint64_t mac = ESP.getEfuseMac();
  snprintf(hostName, sizeof(hostName), HOST_BASE "-%02X%02X", (uint8_t)(mac >> 32), (uint8_t)(mac >> 40));

  cmdQueue = xQueueCreate(16, sizeof(Cmd));
  hp.onPacket = webui::logPacket;
  hp.begin(Serial1, PIN_CN105_RX, PIN_CN105_TX);

  thermostat.begin(MatterThermostat::THERMOSTAT_SEQ_OP_COOLING_HEATING, MatterThermostat::THERMOSTAT_AUTO_MODE_ENABLED);
  fan.begin(50, MatterFan::FAN_MODE_AUTO, MatterFan::FAN_MODE_SEQ_OFF_LOW_MED_HIGH_AUTO);
  dryPlug.begin(false);
  fanOnlyPlug.begin(false);
  swingPlug.begin(false);
  setupCallbacks();

  Matter.begin();

  manualCode = Matter.getManualPairingCode();
  manualDisplay = manualCode.substring(0, 4) + "-" + manualCode.substring(4, 7) + "-" + manualCode.substring(7);
  String url = Matter.getOnboardingQRCodeUrl();
  int i = url.indexOf("data=");
  qrPayload = i >= 0 ? url.substring(i + 5) : url;

  Serial.printf("%s %s — %s\n", DEVICE_BRAND, FW_VERSION, Matter.isDeviceCommissioned() ? "commissioned" : "waiting to be added");
  Serial.printf("Pairing code %s  QR %s\n", manualDisplay.c_str(), qrPayload.c_str());
}

void loop() {
  applyCommands();
  hp.loop();
  syncToMatter();
  networkTick();
  webui::loop();
  ledTick();
  buttonTick();
}
