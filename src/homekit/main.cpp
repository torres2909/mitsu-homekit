// Simon — native Apple HomeKit controller for Mitsubishi Electric aircons.
// Hardware: M5Stack NanoC6 (ESP32-C6) on the indoor unit's CN105 port.
#include <HomeSpan.h>
#include <Preferences.h>
#include <esp_random.h>
#include "Accessory.h"
#include "CN105.h"
#include "Brand.h"
#include "Config.h"
#include "Platform.h"
#include "WebUI.h"

mitsu::CN105 hp;

static char codeBuf[9] = "";
static char codeDisplay[12] = "";
static char payloadBuf[24] = "";
static char apSsid[24] = "";
static char serial[16] = "";
static char hostSuffix[8] = "";
static bool paired = false;

// ---- Platform.h implementation for the shared web UI ----
namespace platform {
const char *brandName() { return DEVICE_BRAND; }
const char *ecosystem() { return "Apple Home"; }
const char *pairingHint() { return "Home app \u2192 + \u2192 Add Accessory, then scan this code."; }
bool paired() { return ::paired; }
const char *pairingCode() { return codeDisplay; }
const char *pairingPayload() { return payloadBuf; }
const char *adminCode() { return codeBuf; }
NetInfo netInfo() {
  NetInfo n;
  n.hostname = WiFi.getHostname();
  n.ip = WiFi.localIP().toString();
  n.ssid = WiFi.SSID();
  n.rssi = WiFi.RSSI();
  return n;
}
bool systemAction(const String &a) {
  if (a == "restart") ESP.restart();
  else if (a == "unpair") homeSpan.processSerialCommand("U");        // remove HomeKit pairings
  else if (a == "wifi-reset") homeSpan.processSerialCommand("X");    // forget Wi-Fi, restart into setup AP
  else if (a == "factory-reset") homeSpan.processSerialCommand("F"); // erase HomeSpan data, restart
  else return false;
  return true;
}
}  // namespace platform

static bool codeAllowed(const char *c) {
  // HomeKit rejects trivial codes
  static const char *banned[] = {"12345678", "87654321"};
  for (auto b : banned)
    if (!strcmp(c, b)) return false;
  for (int i = 1; i < 8; i++)
    if (c[i] != c[0]) return true;
  return false;  // all digits identical
}

// The setup code is either FIXED_SETUP_CODE (same on every device) or a random
// per-device code generated on first boot. It is kept in NVS so the web UI can show it.
static void applyCode(Preferences &prefs, const char *code) {
  strlcpy(codeBuf, code, sizeof(codeBuf));
  homeSpan.setPairingCode(codeBuf);
  prefs.putString("code", codeBuf);
  Serial.printf("HomeKit setup code set to %.3s-%.2s-%.3s\n", codeBuf, codeBuf + 3, codeBuf + 5);
}

static void ensureSetupCode() {
  Preferences prefs;
  prefs.begin("simon", false);
  String stored = prefs.getString("code", "");
  const char *fixed = FIXED_SETUP_CODE;
  bool fixedValid = strlen(fixed) == 8 && strspn(fixed, "0123456789") == 8 && codeAllowed(fixed);
  if (strlen(fixed) && !fixedValid) Serial.println("FIXED_SETUP_CODE is invalid, using a random code");

  if (fixedValid) {
    if (stored != fixed) applyCode(prefs, fixed);
    else strlcpy(codeBuf, fixed, sizeof(codeBuf));
  } else if (stored.length() != 8) {
    char rnd[9];
    do {
      snprintf(rnd, sizeof(rnd), "%08lu", (unsigned long)(esp_random() % 100000000UL));
    } while (!codeAllowed(rnd));
    applyCode(prefs, rnd);
  } else {
    strlcpy(codeBuf, stored.c_str(), sizeof(codeBuf));
  }
  prefs.end();
  snprintf(codeDisplay, sizeof(codeDisplay), "%.3s-%.2s-%.3s", codeBuf, codeBuf + 3, codeBuf + 5);
  HapQR qr;
  strlcpy(payloadBuf, qr.get(atol(codeBuf), QR_SETUP_ID, HAP_CATEGORY), sizeof(payloadBuf));
}

static void onConnect(int count) {
  Serial.printf("Network up (%d): http://%s.local  (%s)\n", count, WiFi.getHostname(),
                WiFi.localIP().toString().c_str());
  webui::begin();
}

static void onPair(boolean isPaired) { paired = isPaired; }
static void onStatus(HS_STATUS st) {
  if (st == HS_PAIRED) paired = true;
  else if (st == HS_PAIRING_NEEDED) paired = false;
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_RGB_POWER, OUTPUT);
  digitalWrite(PIN_RGB_POWER, HIGH);

  uint64_t mac = ESP.getEfuseMac();
  uint8_t m4 = (mac >> 32) & 0xFF, m5 = (mac >> 40) & 0xFF;
  snprintf(apSsid, sizeof(apSsid), DEVICE_BRAND "-%02X%02X", m4, m5);
  snprintf(hostSuffix, sizeof(hostSuffix), "-%02X%02X", m4, m5);
  snprintf(serial, sizeof(serial), "%012llX", mac);

  hp.onPacket = webui::logPacket;
  hp.begin(Serial1, PIN_CN105_RX, PIN_CN105_TX);

  homeSpan.setPortNum(HAP_PORT)
      .setControlPin(PIN_BUTTON)
      .setStatusPixel(PIN_RGB_LED, 240, 100, 20)
      .setStatusAutoOff(60)
      .setHostNameSuffix(hostSuffix)
      .setApSSID(apSsid)
      .setApPassword(AP_PASSWORD)
      .enableAutoStartAP()
      .setQRID(QR_SETUP_ID)
      .setSketchVersion(FW_VERSION)
      .setConnectionCallback(onConnect)
      .setPairCallback(onPair)
      .setStatusCallback(onStatus)
      .setLogLevel(1);

  homeSpan.begin(Category::AirConditioners, "Mitsubishi AC", DEVICE_BRAND);
  ensureSetupCode();

  new SpanAccessory();
  new Service::AccessoryInformation();
  new Characteristic::Identify();
  new Characteristic::Manufacturer("DIY");
  new Characteristic::Model("Simon NanoC6 CN105");
  new Characteristic::SerialNumber(serial);
  new Characteristic::FirmwareRevision(FW_VERSION);

  (new acc::AirConditioner())->setPrimary();
  new acc::ModeSwitch("Dry Mode", mitsu::DRY);
  new acc::ModeSwitch("Fan Only", mitsu::FAN);
  new acc::AutoFanSwitch();
}

void loop() {
  hp.loop();
  homeSpan.poll();
  webui::loop();
}
