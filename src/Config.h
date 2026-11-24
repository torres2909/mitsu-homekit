#pragma once

#define FW_VERSION "1.0.0"
#define DEVICE_BRAND "Simon"

// ---- M5Stack NanoC6 pins ----
// Grove port: Yellow = GPIO2, White = GPIO1, Red = 5V, Black = GND
#define PIN_CN105_RX 2    // <- CN105 pin 4 (TX from indoor unit)
#define PIN_CN105_TX 1    // -> CN105 pin 5 (RX into indoor unit)
#define PIN_BUTTON 9      // on-board button (also BOOT button)
#define PIN_RGB_LED 20    // WS2812 status pixel
#define PIN_RGB_POWER 19  // must be HIGH to power the RGB LED

// ---- network ----
#define HAP_PORT 1201       // HomeKit (HAP) port; port 80 is used by our web UI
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
