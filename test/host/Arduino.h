// Minimal Arduino stubs so CN105.cpp can be unit-tested on a PC.
#pragma once
#include <cstdint>
#include <cstddef>
#include <cmath>
#include <cstring>
#include <string>
#include <strings.h>
#include <deque>
#include <vector>
#include <algorithm>
#define SERIAL_8E1 0
uint32_t millis();
template <class T, class L, class H> T constrain(T v, L lo, H hi) { return v < lo ? lo : (v > hi ? hi : v); }
struct String : std::string {
  String(const char *s = "") : std::string(s) {}
  bool equalsIgnoreCase(const char *o) const { return strcasecmp(c_str(), o) == 0; }
};
struct HardwareSerial {
  std::deque<uint8_t> in;               // bytes the "heat pump" sends to us
  std::vector<std::vector<uint8_t>> out; // packets we wrote
  void begin(unsigned long, int, int, int) {}
  int available() { return (int)in.size(); }
  int read() { int b = in.front(); in.pop_front(); return b; }
  size_t write(const uint8_t *b, size_t n) { out.emplace_back(b, b + n); return n; }
};
