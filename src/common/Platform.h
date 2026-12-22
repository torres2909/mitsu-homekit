// Platform.h — what the shared web UI needs from each firmware variant
// (HomeKit/HomeSpan for "Simon", Matter for "Kenny's Home").
#pragma once
#include <Arduino.h>

namespace platform {

struct NetInfo {
  String hostname;  // e.g. "Simon-A1B2" (without .local)
  String ip;
  String ssid;
  int rssi = 0;
};

const char *brandName();       // shown as the page title, e.g. "Simon"
const char *ecosystem();       // "Apple Home" / "Google Home"
const char *pairingHint();     // one line telling the user how to add it
bool paired();
const char *pairingCode();     // formatted for display, e.g. "204-81-937"
const char *pairingPayload();  // QR code content
const char *adminCode();       // digits that unlock updates/resets
NetInfo netInfo();

// restart | unpair | wifi-reset | factory-reset. Returns false for unknown actions.
// May not return (the device restarts).
bool systemAction(const String &action);

}  // namespace platform
