#include "rtc_clock.h"

#include <RTClib.h>
#include <WiFi.h>
#include <Wire.h>
#include <sys/time.h>
#include <time.h>

#include "config.h"
#include "nvs_store.h"
#include "pins.h"
#include "poolman_sync.h"

namespace lynx {
namespace rtc_clock {
namespace {

RTC_DS3231 g_rtc;
bool g_ok = false;
bool g_timeValid = false;
bool g_syncRequested = true;
bool g_ntpWaiting = false;
uint32_t g_ntpWaitStartMs = 0;
uint32_t g_lastSyncAttemptMs = 0;
uint32_t g_lastSyncOkMs = 0;
String g_tzId;
String g_posixTz;

struct TzMap {
  const char* iana;
  const char* posix;
};

// Compact IANA → POSIX map (ESP Arduino needs POSIX TZ for DST rules).
constexpr TzMap kTzMap[] = {
    {"Australia/Sydney", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Australia/Melbourne", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Australia/Hobart", "AEST-10AEDT,M10.1.0,M4.1.0/3"},
    {"Australia/Brisbane", "AEST-10"},
    {"Australia/Adelaide", "ACST-9:30ACDT,M10.1.0,M4.1.0/3"},
    {"Australia/Darwin", "ACST-9:30"},
    {"Australia/Perth", "AWST-8"},
    {"Pacific/Auckland", "NZST-12NZDT,M9.5.0,M4.1.0/3"},
    {"Pacific/Fiji", "FJT-12FJST,M11.1.0,M1.2.0/3"},
    {"Asia/Tokyo", "JST-9"},
    {"Asia/Singapore", "SGT-8"},
    {"Asia/Shanghai", "CST-8"},
    {"Asia/Hong_Kong", "HKT-8"},
    {"Asia/Kolkata", "IST-5:30"},
    {"Asia/Dubai", "GST-4"},
    {"Europe/London", "GMT0BST,M3.5.0/1,M10.5.0"},
    {"Europe/Paris", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"Europe/Berlin", "CET-1CEST,M3.5.0,M10.5.0/3"},
    {"America/New_York", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Chicago", "CST6CDT,M3.2.0,M11.1.0"},
    {"America/Denver", "MST7MDT,M3.2.0,M11.1.0"},
    {"America/Los_Angeles", "PST8PDT,M3.2.0,M11.1.0"},
    {"America/Phoenix", "MST7"},
    {"America/Toronto", "EST5EDT,M3.2.0,M11.1.0"},
    {"America/Vancouver", "PST8PDT,M3.2.0,M11.1.0"},
    {"Pacific/Honolulu", "HST10"},
    {"UTC", "UTC0"},
    {"Etc/UTC", "UTC0"},
    {"Etc/GMT", "GMT0"},
};

bool looksLikePosix(const String& s) {
  lynx::sync::AppLock _poolmanLock;
  // IANA ids contain '/'; POSIX TZ strings usually do not.
  if (s.indexOf('/') >= 0) {
    return false;
  }
  if (s.indexOf(',') >= 0) {
    return true;
  }
  for (size_t i = 0; i < s.length(); ++i) {
    const char c = s.charAt(i);
    if (c == '+' || c == '-' || (c >= '0' && c <= '9')) {
      return true;
    }
  }
  return false;
}

bool knownIana(const String& id) {
  lynx::sync::AppLock _poolmanLock;
  for (const TzMap& row : kTzMap) {
    if (id.equalsIgnoreCase(row.iana)) {
      return true;
    }
  }
  return false;
}

String canonicalIana(const String& id) {
  lynx::sync::AppLock _poolmanLock;
  for (const TzMap& row : kTzMap) {
    if (id.equalsIgnoreCase(row.iana)) {
      return String(row.iana);
    }
  }
  return id;
}

void applyPosixEnv(const String& posix) {
  lynx::sync::AppLock _poolmanLock;
  g_posixTz = posix;
  setenv("TZ", g_posixTz.c_str(), 1);
  tzset();
}

bool seedSystemFromRtc() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ok) {
    return false;
  }
  const DateTime now = g_rtc.now();
  if (now.year() < 2024) {
    return false;
  }
  const time_t utc = (time_t)now.unixtime();
  struct timeval tv = {};
  tv.tv_sec = utc;
  tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
  g_timeValid = true;
  Serial.printf("[rtc] system time seeded from DS3231 UTC %04u-%02u-%02u %02u:%02u:%02u\n",
                (unsigned)now.year(), (unsigned)now.month(), (unsigned)now.day(),
                (unsigned)now.hour(), (unsigned)now.minute(), (unsigned)now.second());
  return true;
}

bool writeUtcToRtc(time_t utc) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ok || utc < 1700000000) {
    return false;
  }
  g_rtc.adjust(DateTime((uint32_t)utc));
  const DateTime check = g_rtc.now();
  Serial.printf("[rtc] DS3231 UTC written %04u-%02u-%02u %02u:%02u:%02u\n",
                (unsigned)check.year(), (unsigned)check.month(), (unsigned)check.day(),
                (unsigned)check.hour(), (unsigned)check.minute(), (unsigned)check.second());
  return true;
}

void finishNtpSuccess(time_t utc) {
  lynx::sync::AppLock _poolmanLock;
  g_timeValid = true;
  g_lastSyncOkMs = millis();
  g_ntpWaiting = false;

  // Ensure POSIX TZ survived SNTP bring-up before localtime().
  if (g_posixTz.length() > 0) {
    applyPosixEnv(g_posixTz);
  }

  struct tm utcTm {};
  gmtime_r(&utc, &utcTm);
  Serial.printf("[rtc] NTP OK UTC %04d-%02d-%02d %02d:%02d:%02d\n", utcTm.tm_year + 1900,
                utcTm.tm_mon + 1, utcTm.tm_mday, utcTm.tm_hour, utcTm.tm_min, utcTm.tm_sec);

  if (g_ok) {
    writeUtcToRtc(utc);
  } else {
    Serial.println(F("[rtc] NTP OK — no DS3231 to update"));
  }

  struct tm localTm {};
  localtime_r(&utc, &localTm);
  Serial.printf("[rtc] local %02d:%02d (%s)\n", localTm.tm_hour, localTm.tm_min, g_tzId.c_str());
}

void startNtp() {
  lynx::sync::AppLock _poolmanLock;
  Serial.printf("[rtc] NTP sync via %s / %s (TZ=%s POSIX=%s)\n", LYNX_NTP_SERVER_1,
                LYNX_NTP_SERVER_2, g_tzId.c_str(), g_posixTz.c_str());
  // configTime(0,0) calls setTimeZone and OVERWRITES TZ (shows UTC on the TFT —
  // e.g. 04:30 when local is 15:30 / "3:30"). Use configTzTime with our POSIX rule.
  if (g_posixTz.length() > 0) {
    configTzTime(g_posixTz.c_str(), LYNX_NTP_SERVER_1, LYNX_NTP_SERVER_2);
  } else {
    configTzTime(LYNX_DEFAULT_TIMEZONE_POSIX, LYNX_NTP_SERVER_1, LYNX_NTP_SERVER_2);
  }
  // Re-assert in case an older core path still mutates TZ during sntp_init.
  applyPosixEnv(g_posixTz.length() > 0 ? g_posixTz : String(LYNX_DEFAULT_TIMEZONE_POSIX));
  g_ntpWaiting = true;
  g_ntpWaitStartMs = millis();
  g_lastSyncAttemptMs = g_ntpWaitStartMs;
}

}  // namespace

String resolvePosixTz(const String& ianaOrPosix) {
  lynx::sync::AppLock _poolmanLock;
  String in = ianaOrPosix;
  in.trim();
  if (in.length() == 0) {
    in = LYNX_DEFAULT_TIMEZONE;
  }

  for (const TzMap& row : kTzMap) {
    if (in.equalsIgnoreCase(row.iana)) {
      return String(row.posix);
    }
  }

  if (looksLikePosix(in)) {
    return in;
  }

  Serial.printf("[rtc] unknown timezone '%s' — using default %s\n", in.c_str(),
                LYNX_DEFAULT_TIMEZONE);
  for (const TzMap& row : kTzMap) {
    if (String(LYNX_DEFAULT_TIMEZONE).equalsIgnoreCase(row.iana)) {
      return String(row.posix);
    }
  }
  return String(LYNX_DEFAULT_TIMEZONE_POSIX);
}

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  Wire.begin(LYNX_I2C_SDA, LYNX_I2C_SCL);
  g_ok = g_rtc.begin(&Wire);
  if (!g_ok) {
    Serial.println(F("[rtc] DS3231 not found — clock uses NTP/system time only"));
  } else if (g_rtc.lostPower()) {
    Serial.println(F("[rtc] lostPower — waiting for NTP to set UTC"));
  } else {
    Serial.println(F("[rtc] DS3231 ready"));
  }

  String stored;
  if (!nvs::getTimezone(stored) || stored.length() == 0) {
    stored = LYNX_DEFAULT_TIMEZONE;
    nvs::setTimezone(stored);
  }
  applyTimezone(stored, /*persist=*/false);

  if (g_ok && !g_rtc.lostPower()) {
    seedSystemFromRtc();
  }

  g_syncRequested = true;
  return true;
}

bool available() {
  lynx::sync::AppLock _poolmanLock;
  return g_ok;
}

bool applyTimezone(const String& ianaOrPosix, bool persist) {
  lynx::sync::AppLock _poolmanLock;
  String id = ianaOrPosix;
  id.trim();
  if (id.length() == 0) {
    id = LYNX_DEFAULT_TIMEZONE;
  }

  if (knownIana(id)) {
    id = canonicalIana(id);
  } else if (!looksLikePosix(id)) {
    id = LYNX_DEFAULT_TIMEZONE;
  }

  const String posix = resolvePosixTz(id);
  g_tzId = id;
  applyPosixEnv(posix);

  if (persist) {
    nvs::setTimezone(g_tzId);
  }

  Serial.printf("[rtc] timezone → %s (POSIX %s)\n", g_tzId.c_str(), g_posixTz.c_str());
  return true;
}

String timezoneId() {
  lynx::sync::AppLock _poolmanLock;
  return g_tzId;
}

String posixTz() {
  lynx::sync::AppLock _poolmanLock;
  return g_posixTz;
}

void requestSync() {
  lynx::sync::AppLock _poolmanLock;
  g_syncRequested = true;
}

bool timeValid() {
  lynx::sync::AppLock _poolmanLock;
  if (g_timeValid) {
    return true;
  }
  return time(nullptr) >= 1700000000;
}

void loopTick(bool wifiConnected) {
  lynx::sync::AppLock _poolmanLock;
  if (!wifiConnected) {
    g_ntpWaiting = false;
    return;
  }

  const uint32_t now = millis();

  if (g_ntpWaiting) {
    const time_t utc = time(nullptr);
    if (utc >= 1700000000) {
      finishNtpSuccess(utc);
      g_syncRequested = false;
      return;
    }
    if ((now - g_ntpWaitStartMs) >= LYNX_NTP_TIMEOUT_MS) {
      Serial.println(F("[rtc] NTP timeout — will retry"));
      g_ntpWaiting = false;
      g_syncRequested = true;
    }
    return;
  }

  bool want = g_syncRequested;
  if (!want && g_lastSyncOkMs != 0 && (now - g_lastSyncOkMs) >= LYNX_NTP_RESYNC_MS) {
    want = true;
  }
  if (!want) {
    return;
  }

  // Rate-limit back-to-back attempts (failed retries and rapid Wi‑Fi flaps).
  if (g_lastSyncAttemptMs != 0 && (now - g_lastSyncAttemptMs) < LYNX_NTP_RETRY_MS) {
    return;
  }

  g_syncRequested = false;
  startNtp();
}

bool formatHm(char* out, size_t outLen) {
  lynx::sync::AppLock _poolmanLock;
  if (out == nullptr || outLen < 6) {
    return false;
  }

  time_t utc = 0;
  if (g_ok) {
    const DateTime rtcNow = g_rtc.now();
    if (rtcNow.year() >= 2024) {
      utc = (time_t)rtcNow.unixtime();
    }
  }
  if (utc < 1700000000) {
    utc = time(nullptr);
  }
  if (utc < 1700000000) {
    return false;
  }

  struct tm localTm {};
  localtime_r(&utc, &localTm);
  snprintf(out, outLen, "%02d:%02d", localTm.tm_hour, localTm.tm_min);
  return true;
}

}  // namespace rtc_clock
}  // namespace lynx
