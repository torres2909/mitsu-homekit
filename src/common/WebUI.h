#pragma once
#include <Arduino.h>

namespace webui {
// Starts the web UI on port 80. Call once the network is up (safe to call repeatedly).
void begin();
void loop();
// Records a CN105 packet in the debug ring buffer shown at /api/log.
void logPacket(const char *dir, const uint8_t *p, size_t n);
}  // namespace webui
