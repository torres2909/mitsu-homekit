// WebUI.cpp — local control page, JSON API and firmware upload.
//
//   GET  /                 control page
//   GET  /api/state        JSON status
//   POST /api/set          power=on|off mode=heat|cool|auto|dry|fan temp=24.5
//                          fan=auto|quiet|1..4 vane=auto|1..5|swing remote_temp=21.5|off
//   GET  /api/log          last CN105 packets (hex)
//   POST /update           firmware upload (multipart field "firmware", plus "code")
//   POST /api/system       action=restart|unpair|wifi-reset|factory-reset, code=<setup code>
//
// Maintenance actions require the device's pairing code (platform::adminCode()).
// Shared by both firmware variants; anything ecosystem-specific goes through Platform.h.
#include "WebUI.h"
#include <Update.h>
#include <WebServer.h>
#include "CN105.h"
#include "Config.h"
#include "Platform.h"

#ifndef WEB_OTA
#define WEB_OTA 1
#endif

extern mitsu::CN105 hp;

namespace webui {

static WebServer server(80);
static bool started = false;
static bool updateAuthorized = false;
static String updateError;

// ---- packet ring buffer ----
static constexpr int LOG_LINES = 24;
static String logBuf[LOG_LINES];
static int logHead = 0;

void logPacket(const char *dir, const uint8_t *p, size_t n) {
  String line;
  line.reserve(8 + n * 3);
  line += String(millis() / 1000) + "s " + dir + ":";
  char hx[4];
  for (size_t i = 0; i < n; i++) {
    snprintf(hx, sizeof(hx), " %02X", p[i]);
    line += hx;
  }
  logBuf[logHead] = line;
  logHead = (logHead + 1) % LOG_LINES;
}

static bool codeOk() {
  String c = server.arg("code");
  String digits;
  for (char ch : c)
    if (isDigit(ch)) digits += ch;
  return digits.length() && digits == platform::adminCode();
}

static String jsonEscape(const String &s) {
  String o;
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if ((uint8_t)c >= 0x20) o += c;
  }
  return o;
}

static void sendState() {
  const mitsu::State &s = hp.state();
  const platform::NetInfo net = platform::netInfo();
  char room[12];
  if (isnan(s.roomTemp)) strcpy(room, "null");
  else snprintf(room, sizeof(room), "%.1f", s.roomTemp);
  String out;
  out.reserve(1100);
  char buf[400];
  snprintf(buf, sizeof(buf),
           "{\"connected\":%s,\"power\":%s,\"mode\":\"%s\",\"setpoint\":%.1f,\"room\":%s,"
           "\"fan\":\"%s\",\"vane\":\"%s\",\"operating\":%s,\"compressor_hz\":%u,\"isee\":%s,",
           hp.connected() ? "true" : "false", s.power ? "true" : "false", mitsu::modeName(s.mode),
           s.setpoint, room, mitsu::fanName(s.fan), mitsu::vaneName(s.vane),
           s.operating ? "true" : "false", s.compressorHz, s.iSee ? "true" : "false");
  out += buf;
  out += "\"pairing\":{\"platform\":\"" + jsonEscape(platform::ecosystem()) + "\",\"hint\":\"" +
         jsonEscape(platform::pairingHint()) + "\",\"paired\":" + (platform::paired() ? "true" : "false") +
         ",\"code\":\"" + jsonEscape(platform::pairingCode()) + "\",\"payload\":\"" +
         jsonEscape(platform::pairingPayload()) + "\"},";
  out += "\"device\":{\"brand\":\"" + jsonEscape(platform::brandName()) + "\",\"name\":\"" +
         jsonEscape(net.hostname) + "\",\"ip\":\"" + net.ip + "\",\"ssid\":\"" + jsonEscape(net.ssid) + "\",";
  snprintf(buf, sizeof(buf),
           "\"rssi\":%d,\"uptime\":%lu,\"firmware\":\"%s\",\"ota\":%s,\"heap\":%u,\"rx_packets\":%lu,\"rx_errors\":%lu}}",
           net.rssi, (unsigned long)(millis() / 1000), FW_VERSION, WEB_OTA ? "true" : "false", ESP.getFreeHeap(),
           (unsigned long)hp.rxPackets(), (unsigned long)hp.rxErrors());
  out += buf;
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", out);
}

static void handleSet() {
  String err;
  if (server.hasArg("power")) {
    String v = server.arg("power");
    hp.setPower(v == "on" || v == "1" || v == "true");
  }
  if (server.hasArg("mode")) {
    uint8_t m;
    if (mitsu::parseMode(server.arg("mode"), m)) hp.setMode(m);
    else err += "bad mode; ";
  }
  if (server.hasArg("temp")) {
    float t = server.arg("temp").toFloat();
    if (t >= 16 && t <= 31) hp.setSetpoint(t);
    else err += "temp must be 16-31; ";
  }
  if (server.hasArg("fan")) {
    uint8_t f;
    if (mitsu::parseFan(server.arg("fan"), f)) hp.setFan(f);
    else err += "bad fan; ";
  }
  if (server.hasArg("vane")) {
    uint8_t v;
    if (mitsu::parseVane(server.arg("vane"), v)) hp.setVane(v);
    else err += "bad vane; ";
  }
  if (server.hasArg("remote_temp")) {
    String v = server.arg("remote_temp");
    hp.setRemoteTemperature(v == "off" ? NAN : v.toFloat());
  }
  if (err.length()) {
    server.send(400, "application/json", "{\"error\":\"" + err + "\"}");
    return;
  }
  sendState();
}

static void handleLog() {
  String out;
  for (int i = 0; i < LOG_LINES; i++) {
    const String &l = logBuf[(logHead + i) % LOG_LINES];
    if (l.length()) out += l + "\n";
  }
  server.send(200, "text/plain", out);
}

static void handleSystem() {
  if (!codeOk()) {
    server.send(403, "application/json", "{\"error\":\"wrong code\"}");
    return;
  }
  String a = server.arg("action");
  if (a != "restart" && a != "unpair" && a != "wifi-reset" && a != "factory-reset") {
    server.send(400, "application/json", "{\"error\":\"unknown action\"}");
    return;
  }
  server.send(200, "application/json", "{\"ok\":true}");
  delay(300);
  platform::systemAction(a);
}

// ---- firmware upload ----
static void handleUpdateDone() {
  bool ok = updateAuthorized && !Update.hasError() && updateError.isEmpty();
  if (!updateAuthorized) server.send(403, "text/plain", "wrong code\n");
  else if (!ok) server.send(500, "text/plain", "update failed: " + updateError + "\n");
  else server.send(200, "text/plain", "update ok, rebooting\n");
  if (ok) {
    delay(500);
    ESP.restart();
  }
}

static void handleUpdateUpload() {
  HTTPUpload &up = server.upload();
  if (up.status == UPLOAD_FILE_START) {
    // multipart fields arrive in order: the form sends "code" before the file
    updateAuthorized = codeOk();
    updateError = "";
    if (updateAuthorized && !Update.begin(UPDATE_SIZE_UNKNOWN)) updateError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (updateAuthorized && updateError.isEmpty() && Update.write(up.buf, up.currentSize) != up.currentSize)
      updateError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_END) {
    if (updateAuthorized && updateError.isEmpty() && !Update.end(true)) updateError = Update.errorString();
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    Update.abort();
    updateError = "aborted";
  }
}

extern const char INDEX_HTML[];

void begin() {
  if (started) return;
  started = true;
  server.on("/", HTTP_GET, [] { server.send(200, "text/html", INDEX_HTML); });
  server.on("/api/state", HTTP_GET, sendState);
  server.on("/api/set", HTTP_POST, handleSet);
  server.on("/api/log", HTTP_GET, handleLog);
  server.on("/api/system", HTTP_POST, handleSystem);
#if WEB_OTA
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
#endif
  server.onNotFound([] { server.send(404, "text/plain", "not found\n"); });
  server.begin();
}

void loop() {
  if (started) server.handleClient();
}

#include "index_html.h"

}  // namespace webui
