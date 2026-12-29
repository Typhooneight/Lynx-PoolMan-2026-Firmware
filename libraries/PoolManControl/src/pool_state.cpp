#include "pool_state.h"

#include "config.h"
#include "nvs_store.h"
#include "outputs.h"
#include "rtc_clock.h"
#include "temps.h"
#include "poolman_sync.h"

namespace lynx {
namespace pool {
namespace {

Mode g_pumpMode = Mode::Off;
Mode g_solarMode = Mode::Off;
bool g_lightOn = false;
uint8_t g_lightLevel = 100;
bool g_pumpRunning = false;
bool g_solarRunning = false;
bool g_ready = false;

void applyOutputs() {
  lynx::sync::AppLock _poolmanLock;
  outputs::setMainPump(g_pumpRunning);
  outputs::setSolarPump(g_solarRunning);
  outputs::setLight(g_lightOn, g_lightLevel);
}

void persist() {
  lynx::sync::AppLock _poolmanLock;
  nvs::saveLastState((uint8_t)g_pumpMode, (uint8_t)g_solarMode, g_lightOn, g_lightLevel);
}

void evaluateAuto() {
  lynx::sync::AppLock _poolmanLock;
  // Pump Auto MVP: keep filtration running (simple always-on until timer UI lands).
  if (g_pumpMode == Mode::On) {
    g_pumpRunning = true;
  } else if (g_pumpMode == Mode::Off) {
    g_pumpRunning = false;
  } else {
    g_pumpRunning = true;
  }

  if (g_solarMode == Mode::On) {
    g_solarRunning = true;
  } else if (g_solarMode == Mode::Off) {
    g_solarRunning = false;
  } else {
    // Solar Auto: open when roof is meaningfully hotter than pool water.
    const temps::Reading t = temps::current();
    if (t.roofValid && t.poolValid) {
      if (!g_solarRunning && (t.roofC >= t.poolC + LYNX_SOLAR_AUTO_DELTA_C)) {
        g_solarRunning = true;
      } else if (g_solarRunning && (t.roofC <= t.poolC + LYNX_SOLAR_AUTO_CLOSE_DELTA_C)) {
        g_solarRunning = false;
      }
    } else {
      // Without temps, Auto stays off (safe default).
      g_solarRunning = false;
    }
  }

  applyOutputs();
}

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  g_ready = true;
  return true;
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  evaluateAuto();
}

void restoreLastState() {
  lynx::sync::AppLock _poolmanLock;
  uint8_t pump = 0;
  uint8_t solar = 0;
  bool lightOn = false;
  uint8_t level = 100;
  nvs::loadLastState(pump, solar, lightOn, level);
  g_pumpMode = (Mode)pump;
  g_solarMode = (Mode)solar;
  g_lightOn = lightOn;
  g_lightLevel = level > LYNX_LIGHT_LEVEL_MAX ? LYNX_LIGHT_LEVEL_MAX : level;
  evaluateAuto();
}

void setPumpMode(Mode mode, bool persistFlag) {
  lynx::sync::AppLock _poolmanLock;
  g_pumpMode = mode;
  evaluateAuto();
  if (persistFlag) {
    persist();
  }
}

void setSolarMode(Mode mode, bool persistFlag) {
  lynx::sync::AppLock _poolmanLock;
  g_solarMode = mode;
  evaluateAuto();
  if (persistFlag) {
    persist();
  }
}

void setLight(bool on, uint8_t level, bool persistFlag) {
  lynx::sync::AppLock _poolmanLock;
  g_lightOn = on;
  g_lightLevel = level > LYNX_LIGHT_LEVEL_MAX ? LYNX_LIGHT_LEVEL_MAX : level;
  applyOutputs();
  if (persistFlag) {
    persist();
  }
}

void setName(const String& name) {
  lynx::sync::AppLock _poolmanLock;
  nvs::setDisplayName(name);
}

void setLocation(const String& location) {
  lynx::sync::AppLock _poolmanLock;
  nvs::setLocation(location);
}

void setTimezone(const String& timezone) {
  lynx::sync::AppLock _poolmanLock;
  rtc_clock::applyTimezone(timezone, /*persist=*/true);
}

Mode pumpMode() {
  lynx::sync::AppLock _poolmanLock;
  return g_pumpMode;
}

Mode solarMode() {
  lynx::sync::AppLock _poolmanLock;
  return g_solarMode;
}

bool lightOn() {
  lynx::sync::AppLock _poolmanLock;
  return g_lightOn;
}

uint8_t lightLevel() {
  lynx::sync::AppLock _poolmanLock;
  return g_lightLevel;
}

Snapshot snapshot() {
  lynx::sync::AppLock _poolmanLock;
  Snapshot s{};
  s.pumpMode = g_pumpMode;
  s.pumpRunning = g_pumpRunning;
  s.solarMode = g_solarMode;
  s.solarRunning = g_solarRunning;
  s.lightOn = g_lightOn;
  s.lightLevel = g_lightLevel;
  nvs::getDisplayName(s.name);
  nvs::getLocation(s.location);
  s.timezone = rtc_clock::timezoneId();
  if (s.timezone.length() == 0) {
    nvs::getTimezone(s.timezone);
  }

  const temps::Reading t = temps::current();
  s.tempPoolValid = t.poolValid;
  s.tempPoolC = t.poolC;
  s.tempSolarValid = t.solarValid;
  s.tempSolarC = t.solarC;
  s.tempRoofValid = t.roofValid;
  s.tempRoofC = t.roofC;
  s.tempAmbientValid = t.ambientValid;
  s.tempAmbientC = t.ambientC;
  return s;
}

const char* modeToString(Mode mode) {
  lynx::sync::AppLock _poolmanLock;
  switch (mode) {
    case Mode::On:
      return "on";
    case Mode::Auto:
      return "auto";
    case Mode::Off:
    default:
      return "off";
  }
}

bool modeFromString(const String& s, Mode& out) {
  lynx::sync::AppLock _poolmanLock;
  String lower = s;
  lower.toLowerCase();
  if (lower == "off") {
    out = Mode::Off;
    return true;
  }
  if (lower == "on") {
    out = Mode::On;
    return true;
  }
  if (lower == "auto") {
    out = Mode::Auto;
    return true;
  }
  return false;
}

}  // namespace pool
}  // namespace lynx
