#include "hw_cal.h"

#include <Preferences.h>

namespace lynx {
namespace hw_cal {
namespace {

Preferences g_prefs;
bool g_ready = false;

constexpr const char* kNs = "lynx_hw";
constexpr const char* kTouchKey = "touch5";

}  // namespace

bool begin() {
  if (!g_prefs.begin(kNs, false)) {
    Serial.println(F("[hw_cal] Preferences begin failed"));
    return false;
  }
  g_ready = true;
  return true;
}

bool loadTouch(TouchCal& out) {
  out = {};
  out.valid = false;
  if (!g_ready) {
    return false;
  }
  const size_t n = g_prefs.getBytesLength(kTouchKey);
  if (n != sizeof(out.data)) {
    return false;
  }
  if (g_prefs.getBytes(kTouchKey, out.data, sizeof(out.data)) != sizeof(out.data)) {
    return false;
  }
  out.valid = true;
  return true;
}

bool saveTouch(const TouchCal& cal) {
  if (!g_ready) {
    return false;
  }
  const size_t wrote = g_prefs.putBytes(kTouchKey, cal.data, sizeof(cal.data));
  const bool ok = wrote == sizeof(cal.data);
  Serial.printf("[hw_cal] touch save %s {%u,%u,%u,%u,%u}\n", ok ? "ok" : "fail", cal.data[0],
                cal.data[1], cal.data[2], cal.data[3], cal.data[4]);
  return ok;
}

void clearTouch() {
  if (!g_ready) {
    return;
  }
  g_prefs.remove(kTouchKey);
}

}  // namespace hw_cal
}  // namespace lynx
