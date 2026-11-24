// Accessory.h — HomeKit services that mirror the CN105 state.
//
// Apple Home shows one "Air Conditioner" tile made of:
//   * Heater Cooler: on/off, Auto/Heat/Cool, setpoint, fan speed (5 steps), swing
//   * Switch "Dry Mode"
//   * Switch "Fan Only"
//   * Switch "Auto Fan"
#pragma once
#include <HomeSpan.h>
#include "CN105.h"

extern mitsu::CN105 hp;

namespace acc {

using namespace mitsu;

inline bool isClimateMode(uint8_t m) { return m == HEAT || m == COOL || m == AUTO; }

// HomeKit RotationSpeed 1..5  <->  Mitsubishi fan steps (Auto is a separate switch)
inline int fanToSpeed(uint8_t f) {
  switch (f) {
    case FAN_QUIET: return 1;
    case FAN_1: return 2;
    case FAN_2: return 3;
    case FAN_3: return 4;
    case FAN_4: return 5;
  }
  return -1;  // auto: leave the slider where it is
}
inline uint8_t speedToFan(int s) {
  switch (s) {
    case 1: return FAN_QUIET;
    case 2: return FAN_1;
    case 3: return FAN_2;
    case 4: return FAN_3;
    default: return FAN_4;
  }
}

struct AirConditioner : Service::HeaterCooler {
  SpanCharacteristic *active, *current, *target, *temp, *coolTh, *heatTh, *speed, *swing;
  uint32_t seen = 0;

  AirConditioner() : Service::HeaterCooler() {
    active  = new Characteristic::Active(0);
    current = new Characteristic::CurrentHeaterCoolerState(0);
    target  = new Characteristic::TargetHeaterCoolerState(2);
    temp    = new Characteristic::CurrentTemperature(22);
    coolTh  = (new Characteristic::CoolingThresholdTemperature(24))->setRange(16, 31, 0.5);
    heatTh  = (new Characteristic::HeatingThresholdTemperature(22))->setRange(16, 31, 0.5);
    speed   = (new Characteristic::RotationSpeed(3))->setRange(0, 5, 1);
    swing   = new Characteristic::SwingMode(0);
    new Characteristic::ConfiguredName("Air Conditioner");
  }

  boolean update() override {
    if (target->updated()) {
      static const uint8_t map[] = {AUTO, HEAT, COOL};
      hp.setMode(map[target->getNewVal()]);
    }
    if (active->updated()) {
      bool on = active->getNewVal();
      hp.setPower(on);
      // turning on from Dry/Fan mode returns to the selected climate mode
      if (on && !isClimateMode(hp.state().mode) && !target->updated()) {
        static const uint8_t map[] = {AUTO, HEAT, COOL};
        hp.setMode(map[target->getVal()]);
      }
    }
    if (coolTh->updated()) hp.setSetpoint(coolTh->getNewVal<float>());
    else if (heatTh->updated()) hp.setSetpoint(heatTh->getNewVal<float>());
    if (speed->updated() && speed->getNewVal() > 0) hp.setFan(speedToFan(speed->getNewVal()));
    if (swing->updated()) hp.setVane(swing->getNewVal() ? VANE_SWING : VANE_AUTO);
    return true;
  }

  void loop() override {
    if (seen == hp.version()) return;
    seen = hp.version();
    const State &s = hp.state();

    bool on = s.power && isClimateMode(s.mode);
    if (active->getVal() != on) active->setVal(on);

    int t = s.mode == HEAT ? 1 : s.mode == COOL ? 2 : s.mode == AUTO ? 0 : -1;
    if (t >= 0 && target->getVal() != t) target->setVal(t);

    // 0 inactive, 1 idle, 2 heating, 3 cooling
    int cur = 0;
    if (on) {
      if (!s.operating) cur = 1;
      else if (s.mode == HEAT) cur = 2;
      else if (s.mode == COOL) cur = 3;
      else cur = (!isnan(s.roomTemp) && s.roomTemp < s.setpoint) ? 2 : 3;
    }
    if (current->getVal() != cur) current->setVal(cur);

    if (!isnan(s.roomTemp) && fabsf(temp->getVal<float>() - s.roomTemp) > 0.01f) temp->setVal(s.roomTemp);
    if (fabsf(coolTh->getVal<float>() - s.setpoint) > 0.01f) coolTh->setVal(s.setpoint);
    if (fabsf(heatTh->getVal<float>() - s.setpoint) > 0.01f) heatTh->setVal(s.setpoint);

    int sp = fanToSpeed(s.fan);
    if (sp > 0 && speed->getVal() != sp) speed->setVal(sp);

    int sw = s.vane == VANE_SWING ? 1 : 0;
    if (swing->getVal() != sw) swing->setVal(sw);
  }
};

// A switch that is ON while the unit is powered in a given mode (Dry / Fan).
struct ModeSwitch : Service::Switch {
  SpanCharacteristic *on;
  uint8_t mode;
  uint32_t seen = 0;

  ModeSwitch(const char *name, uint8_t m) : Service::Switch(), mode(m) {
    on = new Characteristic::On(0);
    new Characteristic::ConfiguredName(name);
  }

  boolean update() override {
    if (on->getNewVal()) { hp.setMode(mode); hp.setPower(true); }
    else if (hp.state().mode == mode) hp.setPower(false);
    return true;
  }

  void loop() override {
    if (seen == hp.version()) return;
    seen = hp.version();
    bool v = hp.state().power && hp.state().mode == mode;
    if (on->getVal() != v) on->setVal(v);
  }
};

struct AutoFanSwitch : Service::Switch {
  SpanCharacteristic *on;
  uint32_t seen = 0;

  AutoFanSwitch() : Service::Switch() {
    on = new Characteristic::On(1);
    new Characteristic::ConfiguredName("Auto Fan");
  }

  boolean update() override {
    hp.setFan(on->getNewVal() ? FAN_AUTO : FAN_2);
    return true;
  }

  void loop() override {
    if (seen == hp.version()) return;
    seen = hp.version();
    bool v = hp.state().fan == FAN_AUTO;
    if (on->getVal() != v) on->setVal(v);
  }
};

}  // namespace acc
