#include "rtc_clock.h"

#include <RTClib.h>
#include <Wire.h>

#include "pins.h"

namespace lynx {
namespace rtc_clock {
namespace {

RTC_DS3231 g_rtc;
bool g_ok = false;

}  // namespace

bool begin() {
  Wire.begin(LYNX_I2C_SDA, LYNX_I2C_SCL);
  g_ok = g_rtc.begin(&Wire);
  if (!g_ok) {
    Serial.println(F("[rtc] DS3231 not found — clock hidden on UI"));
    return false;
  }
  if (g_rtc.lostPower()) {
    // Leave chip time alone if already set; only seed if oscillator was lost.
    Serial.println(F("[rtc] lostPower — leaving time unset until host sync"));
  }
  Serial.println(F("[rtc] DS3231 ready"));
  return true;
}

bool available() {
  return g_ok;
}

bool formatHm(char* out, size_t outLen) {
  if (!g_ok || out == nullptr || outLen < 6) {
    return false;
  }
  const DateTime now = g_rtc.now();
  snprintf(out, outLen, "%02u:%02u", (unsigned)now.hour(), (unsigned)now.minute());
  return true;
}

}  // namespace rtc_clock
}  // namespace lynx
