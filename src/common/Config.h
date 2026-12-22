#pragma once

#define FW_VERSION "1.1.0"

// ---- M5Stack NanoC6 pins ----
// Grove port: Yellow = GPIO2, White = GPIO1, Red = 5V, Black = GND
#define PIN_CN105_RX 2    // <- CN105 pin 4 (TX from indoor unit)
#define PIN_CN105_TX 1    // -> CN105 pin 5 (RX into indoor unit)
#define PIN_BUTTON 9      // on-board button (also BOOT button)
#define PIN_RGB_LED 20    // WS2812 status pixel
#define PIN_RGB_POWER 19  // must be HIGH to power the RGB LED
