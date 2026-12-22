// "Simon" — Apple HomeKit firmware (HomeSpan)
#pragma once

#define DEVICE_BRAND "Simon"

#define HAP_PORT 1201            // HomeKit (HAP) port; port 80 is used by the web UI
#define AP_PASSWORD "simonhome"  // password of the setup Wi-Fi "Simon-XXXX"
#define QR_SETUP_ID "SIMN"       // 4-char setup ID embedded in the HomeKit QR code
#define HAP_CATEGORY 21          // HomeKit category: Air Conditioner

// HomeKit setup code.
//   ""          -> every device generates its own random code on first boot (default)
//   "20481937"  -> every device uses this same 8-digit code
// Trivial codes (12345678, 87654321, 11111111, ...) are rejected by HomeKit.
#ifndef FIXED_SETUP_CODE
#define FIXED_SETUP_CODE ""
#endif
