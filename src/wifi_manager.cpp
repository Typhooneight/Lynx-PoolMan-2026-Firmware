#include "wifi_manager.h"

#include <WiFi.h>

#include "captive_portal.h"
#include "config.h"
#include "factory_store.h"
#include "nvs_store.h"
#include "pins.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace lynx {
namespace wifi {
namespace {

bool g_started = false;
uint32_t g_btnPressedAtMs = 0;
bool g_portalHoldFired = false;
bool g_resetHoldFired = false;
uint32_t g_lastReconnectMs = 0;

bool g_softAp = false;
String g_softApName;
uint32_t g_softApDeadlineMs = 0;
bool g_portalLed = false;
bool g_ledForcedOff = false;
/** After portal Exit, do not auto-reopen SoftAP until button / wipe / reboot. */
bool g_softApUserExited = false;

enum class LedMode : uint8_t { Off, On, SlowBlink, PortalFlash };
LedMode g_ledMode = LedMode::Off;

void setStatusLedRaw(bool on) {
  digitalWrite(LYNX_STATUS_LED_PIN, on ? HIGH : LOW);
}

void applyLedMode() {
  if (g_ledForcedOff) {
    setStatusLedRaw(false);
    return;
  }
  const uint32_t now = millis();
  switch (g_ledMode) {
    case LedMode::Off:
      setStatusLedRaw(false);
      break;
    case LedMode::On:
      setStatusLedRaw(true);
      break;
    case LedMode::SlowBlink:
      setStatusLedRaw(((now / 400) % 2) == 0);
      break;
    case LedMode::PortalFlash: {
      // 5 Hz, 10% duty: 20 ms on / 180 ms off.
      const uint32_t phase = now % LYNX_SOFTAP_LED_PERIOD_MS;
      setStatusLedRaw(phase < LYNX_SOFTAP_LED_ON_MS);
      break;
    }
  }
}

String last4Suffix() {
  String serial;
  if (factory::getSerial(serial) && serial.length() >= 4) {
    String s = serial.substring(serial.length() - 4);
    s.toUpperCase();
    return s;
  }
  String deviceId;
  if (nvs::getDeviceId(deviceId) && deviceId.length() > 0) {
    String hex;
    for (size_t i = 0; i < deviceId.length(); ++i) {
      const char c = deviceId.charAt(i);
      if (c != '-') {
        hex += c;
      }
    }
    hex.toUpperCase();
    if (hex.length() >= 4) {
      return hex.substring(hex.length() - 4);
    }
  }
  uint64_t mac = ESP.getEfuseMac();
  char buf[5];
  snprintf(buf, sizeof(buf), "%04X", (unsigned)(mac & 0xffff));
  return String(buf);
}

String buildSoftApSsid() {
  return String(LYNX_PRODUCT_NAME) + "-" + last4Suffix();
}

void stopSoftApInternal() {
  if (!g_softAp) {
    return;
  }
  portal::end();
  WiFi.softAPdisconnect(true);
  g_softAp = false;
  g_softApName = "";
  g_portalLed = false;
  if (hasStoredSsid() || isConnected()) {
    WiFi.mode(WIFI_STA);
  } else {
    WiFi.mode(WIFI_OFF);
    delay(20);
    WiFi.mode(WIFI_STA);
  }
  Serial.println(F("[wifi] SoftAP stopped"));
}

void startSoftApInternal(uint32_t durationMs, bool portalLed) {
  g_softApUserExited = false;
  g_softApName = buildSoftApSsid();
  g_softApDeadlineMs = millis() + durationMs;
  g_portalLed = portalLed;
  if (portalLed) {
    g_ledForcedOff = false;
    g_ledMode = LedMode::PortalFlash;
  }

  if (g_softAp) {
    // Refresh dwell / LED policy; keep existing SoftAP + portal.
    Serial.printf("[wifi] SoftAP refresh ssid=%s duration_ms=%lu led=%d\n", g_softApName.c_str(),
                  (unsigned long)durationMs, portalLed ? 1 : 0);
    return;
  }

  // AP+STA so portal can join a home network while SoftAP stays up.
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(g_softApName.c_str(), nullptr, LYNX_SOFTAP_CHANNEL, 0, LYNX_SOFTAP_MAX_CLIENTS);
  delay(80);
  const IPAddress apIp = WiFi.softAPIP();
  portal::begin(apIp);
  g_softAp = true;
  Serial.printf("[wifi] SoftAP ssid=%s ip=%s duration_ms=%lu led=%d\n", g_softApName.c_str(),
                apIp.toString().c_str(), (unsigned long)durationMs, portalLed ? 1 : 0);
}

void handleButton() {
  // Pulled normally LOW; press = HIGH.
  const bool pressed = digitalRead(LYNX_USER_BUTTON_PIN) == HIGH;
  if (pressed) {
    if (g_btnPressedAtMs == 0) {
      g_btnPressedAtMs = millis();
      g_portalHoldFired = false;
      g_resetHoldFired = false;
    }
    const uint32_t held = millis() - g_btnPressedAtMs;

    if (!g_portalHoldFired && held >= LYNX_WIFI_PORTAL_HOLD_MS && held < LYNX_WIFI_RESET_HOLD_MS) {
      g_portalHoldFired = true;
      Serial.println(F("[wifi] RXD0 hold 3s — SoftAP + portal (5 min, 5Hz LED)"));
      startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
    }

    if (!g_resetHoldFired && held >= LYNX_WIFI_RESET_HOLD_MS) {
      g_resetHoldFired = true;
      Serial.println(F("[wifi] RXD0 hold 10s — clear Wi‑Fi, SoftAP ≥5 min, LED off"));
      nvs::clearWifi();
      WiFi.disconnect(true, true);
      g_ledForcedOff = true;
      g_ledMode = LedMode::Off;
      setStatusLedRaw(false);
      // SoftAP for at least 5 minutes; LED stays off.
      startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/false);
    }
  } else {
    g_btnPressedAtMs = 0;
    g_portalHoldFired = false;
    g_resetHoldFired = false;
  }
}

void serviceSoftAp() {
  if (!g_softAp) {
    return;
  }
  portal::loop();

  if (portal::saveRequested()) {
    portal::clearSaveRequest();
    const String ssid = portal::pendingSsid();
    const String pass = portal::pendingPass();
    if (ssid.length() > 0) {
      nvs::setWifi(ssid, pass);
      Serial.printf("[wifi] portal saved ssid=%s\n", ssid.c_str());
      g_ledForcedOff = false;
    }
  }

  if (portal::exitRequested()) {
    portal::clearExitRequest();
    Serial.println(F("[wifi] portal Exit — disabling SoftAP"));
    g_softApUserExited = true;
    stopSoftApInternal();
    return;
  }

  // Active SoftAP client keeps SoftAP alive past the deadline.
  const uint8_t clients = WiFi.softAPgetStationNum();
  if (clients > 0) {
    return;
  }
  if ((int32_t)(millis() - g_softApDeadlineMs) >= 0) {
    Serial.println(F("[wifi] SoftAP dwell expired (no clients)"));
    stopSoftApInternal();
  }
}

}  // namespace

bool begin() {
  pinMode(LYNX_STATUS_LED_PIN, OUTPUT);
  setStatusLedRaw(false);
  // Idle LOW with internal pulldown; external pulldown OK too.
  pinMode(LYNX_USER_BUTTON_PIN, INPUT_PULLDOWN);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  g_started = true;
  g_ledMode = LedMode::Off;
  return true;
}

bool hasStoredSsid() {
  String ssid;
  return nvs::getWifiSsid(ssid) && ssid.length() > 0;
}

bool connectFromNvs(uint32_t timeoutMs) {
  if (!g_started) {
    begin();
  }

  String ssid;
  String pass;
#if defined(LYNX_HAVE_SECRETS)
#if defined(LYNX_DEV_WIFI_SSID) && defined(LYNX_DEV_WIFI_PASS)
  if (!hasStoredSsid()) {
    nvs::setWifi(LYNX_DEV_WIFI_SSID, LYNX_DEV_WIFI_PASS);
  }
#endif
#endif

  if (!nvs::getWifiSsid(ssid) || ssid.length() == 0) {
    Serial.println(F("[wifi] no SSID in NVS — SoftAP + portal required"));
    startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
    return false;
  }
  nvs::getWifiPass(pass);

  Serial.printf("[wifi] connecting ssid=%s\n", ssid.c_str());
  g_ledMode = LedMode::SlowBlink;
  WiFi.begin(ssid.c_str(), pass.c_str());

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    applyLedMode();
    delay(50);
    yield();
  }

  const bool ok = WiFi.status() == WL_CONNECTED;
  if (ok) {
    g_ledForcedOff = false;
    g_ledMode = LedMode::On;
    setStatusLedRaw(true);
    Serial.printf("[wifi] ok ip=%s rssi=%d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else {
    g_ledMode = LedMode::SlowBlink;
    Serial.println(F("[wifi] connect failed — SoftAP + BLE still available"));
    startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
  }
  return ok;
}

bool isConnected() {
  return WiFi.status() == WL_CONNECTED;
}

bool softApActive() { return g_softAp; }

void startSoftAp(uint32_t durationMs, bool portalLed) {
  startSoftApInternal(durationMs, portalLed);
}

void stopSoftAp() { stopSoftApInternal(); }

String softApSsid() { return g_softApName; }

void loop() {
  handleButton();
  serviceSoftAp();

  if (isConnected()) {
    if (!g_ledForcedOff && !g_portalLed) {
      g_ledMode = LedMode::On;
    }
  } else if (hasStoredSsid() && !g_softAp) {
    g_ledMode = LedMode::SlowBlink;
    const uint32_t now = millis();
    if (now - g_lastReconnectMs >= 15000) {
      g_lastReconnectMs = now;
      String ssid;
      String pass;
      if (nvs::getWifiSsid(ssid) && ssid.length() > 0) {
        nvs::getWifiPass(pass);
        Serial.println(F("[wifi] reconnect attempt"));
        WiFi.disconnect();
        WiFi.begin(ssid.c_str(), pass.c_str());
      }
    }
  } else if (!hasStoredSsid() && !g_softAp && !g_softApUserExited) {
    // Credentials missing outside SoftAP — reopen portal (unless user Exited).
    startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
  }

  applyLedMode();
}

}  // namespace wifi
}  // namespace lynx
