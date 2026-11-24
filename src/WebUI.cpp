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
// Maintenance actions require the 8-digit HomeKit setup code, so only someone
// who can see the device label/page can reflash or reset it.
#include "WebUI.h"
#include <HomeSpan.h>
#include <Update.h>
#include <WebServer.h>
#include <WiFi.h>
#include "CN105.h"
#include "Config.h"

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
  c.replace("-", "");
  c.trim();
  return c == setupCode();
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
  char buf[900];
  char room[12];
  if (isnan(s.roomTemp)) strcpy(room, "null");
  else snprintf(room, sizeof(room), "%.1f", s.roomTemp);
  snprintf(buf, sizeof(buf),
           "{\"connected\":%s,\"power\":%s,\"mode\":\"%s\",\"setpoint\":%.1f,\"room\":%s,"
           "\"fan\":\"%s\",\"vane\":\"%s\",\"operating\":%s,\"compressor_hz\":%u,\"isee\":%s,"
           "\"homekit\":{\"paired\":%s,\"code\":\"%.3s-%.2s-%.3s\",\"payload\":\"%s\"},"
           "\"device\":{\"name\":\"%s\",\"ip\":\"%s\",\"ssid\":\"%s\",\"rssi\":%d,\"uptime\":%lu,"
           "\"firmware\":\"%s\",\"heap\":%u,\"rx_packets\":%lu,\"rx_errors\":%lu}}",
           hp.connected() ? "true" : "false", s.power ? "true" : "false", mitsu::modeName(s.mode),
           s.setpoint, room, mitsu::fanName(s.fan), mitsu::vaneName(s.vane),
           s.operating ? "true" : "false", s.compressorHz, s.iSee ? "true" : "false",
           isPaired() ? "true" : "false", setupCode(), setupCode() + 3, setupCode() + 5, setupPayload(),
           WiFi.getHostname(), WiFi.localIP().toString().c_str(), jsonEscape(WiFi.SSID()).c_str(),
           WiFi.RSSI(), (unsigned long)(millis() / 1000), FW_VERSION, ESP.getFreeHeap(),
           (unsigned long)hp.rxPackets(), (unsigned long)hp.rxErrors());
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", buf);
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
    server.send(403, "application/json", "{\"error\":\"wrong setup code\"}");
    return;
  }
  String a = server.arg("action");
  const char *cmd = nullptr;
  if (a == "restart") cmd = "R";
  else if (a == "unpair") cmd = "U";        // remove all HomeKit pairings
  else if (a == "wifi-reset") cmd = "X";    // forget Wi-Fi, reboot into setup AP
  else if (a == "factory-reset") cmd = "F"; // erase everything HomeSpan stores
  if (!cmd) {
    server.send(400, "application/json", "{\"error\":\"unknown action\"}");
    return;
  }
  server.send(200, "application/json", "{\"ok\":true}");
  delay(300);
  homeSpan.processSerialCommand(cmd);
  if (a != "unpair") ESP.restart();
}

// ---- firmware upload ----
static void handleUpdateDone() {
  bool ok = updateAuthorized && !Update.hasError() && updateError.isEmpty();
  if (!updateAuthorized) server.send(403, "text/plain", "wrong setup code\n");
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
  server.on("/update", HTTP_POST, handleUpdateDone, handleUpdateUpload);
  server.onNotFound([] { server.send(404, "text/plain", "not found\n"); });
  server.begin();
}

void loop() {
  if (started) server.handleClient();
}

// ---------------------------------------------------------------------------
const char INDEX_HTML[] = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>MitsuHome</title>
<style>
:root{--bg:#f4f5f7;--card:#fff;--fg:#16181d;--mut:#6b7280;--line:#e5e7eb;--acc:#2563eb;--on:#16a34a;--bad:#dc2626}
@media (prefers-color-scheme:dark){:root{--bg:#0f1115;--card:#181b21;--fg:#e8eaed;--mut:#9aa0aa;--line:#2a2f37;--acc:#60a5fa;--on:#22c55e;--bad:#f87171}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:15px/1.45 system-ui,-apple-system,sans-serif}
main{max-width:560px;margin:0 auto;padding:16px}
h1{font-size:20px;margin:4px 0 16px;display:flex;align-items:center;gap:8px}
h2{font-size:13px;text-transform:uppercase;letter-spacing:.04em;color:var(--mut);margin:0 0 12px}
.card{background:var(--card);border:1px solid var(--line);border-radius:12px;padding:16px;margin-bottom:16px}
.dot{width:10px;height:10px;border-radius:50%;background:var(--bad);display:inline-block}.dot.ok{background:var(--on)}
.big{display:flex;align-items:baseline;justify-content:space-between}
.temp{font-size:44px;font-weight:600;font-variant-numeric:tabular-nums}
.mut{color:var(--mut)}.row{display:flex;gap:8px;flex-wrap:wrap;margin-top:12px}
button,select,input{font:inherit;color:inherit;background:var(--bg);border:1px solid var(--line);border-radius:8px;padding:8px 12px}
button{cursor:pointer}button.sel{background:var(--acc);border-color:var(--acc);color:#fff}
button.power{min-width:88px}button.power.on{background:var(--on);border-color:var(--on);color:#fff}
.sp{display:flex;align-items:center;gap:12px}.sp b{font-size:24px;min-width:72px;text-align:center;font-variant-numeric:tabular-nums}
label{display:block;font-size:13px;color:var(--mut);margin-bottom:4px}
.grid{display:grid;grid-template-columns:1fr 1fr;gap:12px}
dl{display:grid;grid-template-columns:auto 1fr;gap:4px 12px;margin:0;font-size:14px}dt{color:var(--mut)}dd{margin:0;word-break:break-all}
#qr{background:#fff;padding:8px;border-radius:8px;width:max-content}
.code{font-size:22px;font-weight:600;letter-spacing:.06em;font-variant-numeric:tabular-nums}
.hk{display:flex;gap:16px;align-items:center;flex-wrap:wrap}
pre{font-size:11px;overflow:auto;max-height:200px;background:var(--bg);padding:8px;border-radius:8px}
.danger{color:var(--bad)}
</style></head><body><main>
<h1><span id="link" class="dot"></span>MitsuHome <span class="mut" id="name" style="font-weight:400;font-size:14px"></span></h1>

<div class="card">
  <div class="big"><div><div class="mut">Room</div><div class="temp" id="room">--</div></div>
  <button class="power" id="power">--</button></div>
  <div class="mut" id="activity"></div>
  <div class="row" id="modes"></div>
  <div class="row sp"><button id="minus">−</button><b id="sp">--</b><button id="plus">+</button><span class="mut">setpoint</span></div>
  <div class="grid" style="margin-top:12px">
    <div><label for="fan">Fan</label><select id="fan"></select></div>
    <div><label for="vane">Vane</label><select id="vane"></select></div>
  </div>
</div>

<div class="card"><h2>Apple Home</h2>
  <div class="hk"><div id="qr"></div><div>
    <div class="code" id="code">---</div><div class="mut" id="paired"></div>
    <p class="mut" style="font-size:13px">Home app → + → Add Accessory → scan this code, or choose “More options” and enter the code.</p>
  </div></div>
</div>

<div class="card"><h2>Device</h2><dl id="dev"></dl></div>

<div class="card"><h2>Maintenance</h2>
  <label for="scode">Setup code (required)</label>
  <input id="scode" inputmode="numeric" placeholder="12345678" style="width:100%">
  <form id="fw" style="margin-top:12px"><label for="file">Firmware (.bin)</label>
    <div class="row" style="margin-top:0"><input type="file" id="file" accept=".bin"><button>Upload</button></div></form>
  <div class="row">
    <button data-a="restart">Restart</button><button data-a="unpair">Remove HomeKit pairing</button>
    <button data-a="wifi-reset">Reset Wi-Fi</button><button class="danger" data-a="factory-reset">Factory reset</button>
  </div>
  <p class="mut" id="msg"></p>
  <details><summary class="mut">CN105 packet log</summary><pre id="log"></pre></details>
</div>
</main>
<script src="https://cdnjs.cloudflare.com/ajax/libs/qrcodejs/1.0.0/qrcode.min.js"></script>
<script>
const $=id=>document.getElementById(id);let st=null,qrDone=false;
const MODES=[["auto","Auto"],["cool","Cool"],["heat","Heat"],["dry","Dry"],["fan","Fan"]];
const FANS=["auto","quiet","1","2","3","4"],VANES=["auto","1","2","3","4","5","swing"];
FANS.forEach(f=>$("fan").add(new Option(f[0].toUpperCase()+f.slice(1),f)));
VANES.forEach(v=>$("vane").add(new Option(v[0].toUpperCase()+v.slice(1),v)));
MODES.forEach(([k,l])=>{const b=document.createElement("button");b.textContent=l;b.dataset.m=k;b.onclick=()=>set({power:"on",mode:k});$("modes").append(b)});
async function set(p){const r=await fetch("/api/set",{method:"POST",body:new URLSearchParams(p)});if(r.ok)render(await r.json())}
$("power").onclick=()=>set({power:st&&st.power?"off":"on"});
$("plus").onclick=()=>st&&set({temp:Math.min(31,st.setpoint+0.5)});
$("minus").onclick=()=>st&&set({temp:Math.max(16,st.setpoint-0.5)});
$("fan").onchange=e=>set({fan:e.target.value});$("vane").onchange=e=>set({vane:e.target.value});
function render(s){st=s;
 $("link").className="dot"+(s.connected?" ok":"");$("name").textContent=s.device.name;
 $("room").textContent=s.room==null?"--":s.room.toFixed(1)+"°";
 $("power").textContent=s.power?"On":"Off";$("power").className="power"+(s.power?" on":"");
 $("activity").textContent=!s.connected?"Not connected to the indoor unit":s.power?(s.operating?"Running · compressor "+s.compressor_hz+" Hz":"Idle"):"Standby";
 document.querySelectorAll("#modes button").forEach(b=>b.className=s.power&&b.dataset.m==s.mode?"sel":"");
 $("sp").textContent=s.setpoint.toFixed(1)+"°";
 if(document.activeElement!=$("fan"))$("fan").value=s.fan;if(document.activeElement!=$("vane"))$("vane").value=s.vane;
 $("code").textContent=s.homekit.code;$("paired").textContent=s.homekit.paired?"Paired with Apple Home":"Not paired yet";
 if(!qrDone&&window.QRCode){new QRCode($("qr"),{text:s.homekit.payload,width:128,height:128});qrDone=true}
 const d=s.device,up=d.uptime;
 $("dev").innerHTML=[["Hostname",d.name+".local"],["IP",d.ip],["Wi-Fi",d.ssid+" ("+d.rssi+" dBm)"],["Firmware",d.firmware],
  ["Uptime",Math.floor(up/3600)+"h "+Math.floor(up%3600/60)+"m"],["CN105",(s.connected?"connected":"no reply")+" · "+d.rx_packets+" rx / "+d.rx_errors+" err"],
  ["Free heap",Math.round(d.heap/1024)+" KB"]].map(([k,v])=>`<dt>${k}</dt><dd>${String(v).replace(/</g,"&lt;")}</dd>`).join("")}
async function poll(){try{render(await (await fetch("/api/state")).json())}catch(e){}}
async function pollLog(){if($("log").closest("details").open)$("log").textContent=await (await fetch("/api/log")).text()}
setInterval(poll,3000);setInterval(pollLog,3000);poll();
const msg=t=>$("msg").textContent=t;
document.querySelectorAll("[data-a]").forEach(b=>b.onclick=async()=>{
 if(b.dataset.a!="restart"&&!confirm(b.textContent+"?"))return;
 const r=await fetch("/api/system",{method:"POST",body:new URLSearchParams({action:b.dataset.a,code:$("scode").value})});
 msg(r.ok?b.textContent+" done.":"Failed: "+(await r.json()).error)});
$("fw").onsubmit=async e=>{e.preventDefault();const f=$("file").files[0];if(!f)return msg("Choose a .bin file first.");
 const fd=new FormData();fd.append("code",$("scode").value);fd.append("firmware",f);msg("Uploading… keep this page open.");
 const r=await fetch("/update",{method:"POST",body:fd});msg(await r.text())};
</script></body></html>)HTML";

}  // namespace webui
