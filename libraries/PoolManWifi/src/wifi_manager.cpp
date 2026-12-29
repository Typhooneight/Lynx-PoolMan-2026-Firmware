#include "wifi_manager.h"

#include <WiFi.h>

#include "captive_portal.h"
#include "config.h"
#include "factory_store.h"
#include "http_device_api.h"
#include "nvs_store.h"
#include "pins.h"

#include "poolman_sync.h"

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
/** SoftAP button on RXD0 shares UART0 RX — arm after factory UART window. */
bool g_userBtnArmed = false;
uint32_t g_userBtnArmAtMs = 0;

bool g_softAp = false;
String g_softApName;
uint32_t g_softApDeadlineMs = 0;
bool g_portalLed = false;
bool g_ledForcedOff = false;
/** After portal Exit, do not auto-reopen SoftAP until button / wipe / reboot. */
bool g_softApUserExited = false;
bool g_hadStaLink = false;
/** BLE advertise/connect window — keep SoftAP down for reliable GAP/GATT. */
bool g_holdSoftApForBle = false;
/** Missing-creds SoftAP start deferred so BLE can advertise first (0 = not deferred). */
uint32_t g_softApDeferUntilMs = 0;

/**
 * Status LED patterns (GPIO21, active HIGH) — Andrew 2026-12-13.
 * SoftAP-active overrides STA/server when portal LED is enabled.
 */
enum class LedMode : uint8_t {
  Off = 0,             // Not connected
  ConnectingWifi,      // 0.25 Hz, 5% on
  WifiConnected,       // 1 Hz, 5% on
  ConnectingServer,    // 1 Hz, 50% on
  ServerConnected,     // solid ON
  SoftApActive,        // 5 Hz, 10% on
};
LedMode g_ledMode = LedMode::Off;

void setStatusLedRaw(bool on) {
  lynx::sync::AppLock _poolmanLock;
  digitalWrite(LYNX_STATUS_LED_PIN, on ? HIGH : LOW);
}

void applyDutyFlash(uint32_t periodMs, uint32_t onMs) {
  lynx::sync::AppLock _poolmanLock;
  const uint32_t phase = millis() % periodMs;
  setStatusLedRaw(phase < onMs);
}

LedMode resolveLedMode() {
  lynx::sync::AppLock _poolmanLock;
  // 10s Wi‑Fi wipe: SoftAP may be up but LED stays forced off.
  if (g_ledForcedOff) {
    return LedMode::Off;
  }
  // SoftAP-active pattern matches / overrides while SoftAP portal LED is on
  // (missing creds, failed join, or RXD0 3s hold).
  if (g_softAp && g_portalLed) {
    return LedMode::SoftApActive;
  }

  if (isConnected()) {
    if (http_api::hasDeviceIdentity()) {
      switch (http_api::serverLink()) {
        case http_api::ServerLink::Connected:
          return LedMode::ServerConnected;
        case http_api::ServerLink::Connecting:
        case http_api::ServerLink::None:
        default:
          return LedMode::ConnectingServer;
      }
    }
    return LedMode::WifiConnected;
  }

  if (hasStoredSsid()) {
    return LedMode::ConnectingWifi;
  }
  return LedMode::Off;
}

void applyLedMode() {
  lynx::sync::AppLock _poolmanLock;
  if (g_ledForcedOff) {
    setStatusLedRaw(false);
    return;
  }
  switch (g_ledMode) {
    case LedMode::Off:
      setStatusLedRaw(false);
      break;
    case LedMode::ServerConnected:
      setStatusLedRaw(true);
      break;
    case LedMode::ConnectingWifi:
      applyDutyFlash(LYNX_LED_WIFI_CONNECTING_PERIOD_MS, LYNX_LED_WIFI_CONNECTING_ON_MS);
      break;
    case LedMode::WifiConnected:
      applyDutyFlash(LYNX_LED_WIFI_UP_PERIOD_MS, LYNX_LED_WIFI_UP_ON_MS);
      break;
    case LedMode::ConnectingServer:
      applyDutyFlash(LYNX_LED_SERVER_CONNECTING_PERIOD_MS, LYNX_LED_SERVER_CONNECTING_ON_MS);
      break;
    case LedMode::SoftApActive:
      applyDutyFlash(LYNX_SOFTAP_LED_PERIOD_MS, LYNX_SOFTAP_LED_ON_MS);
      break;
  }
}

/** Same alnum last4 as BLE GAP / Ace Host / iOS (not raw string tail). */
String last4Suffix() {
  lynx::sync::AppLock _poolmanLock;
  String serial;
  if (factory::getSerial(serial) && serial.length() >= 4) {
    String alnum;
    for (size_t i = 0; i < serial.length(); ++i) {
      const char c = serial.charAt(i);
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        alnum += (char)((c >= 'a' && c <= 'z') ? (c - 'a' + 'A') : c);
      }
    }
    if (alnum.length() >= 4) {
      return alnum.substring(alnum.length() - 4);
    }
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
  lynx::sync::AppLock _poolmanLock;
  return String(LYNX_PRODUCT_NAME) + "-" + last4Suffix();
}

/**
 * Stop SoftAP. When `forBle`, stay on WIFI_STA without WIFI_OFF — flipping the
 * radio off while NimBLE is connected drops GATT on ESP32-S3.
 */
void stopSoftApInternal(bool forBle = false) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_softAp) {
    return;
  }
  portal::end();
  WiFi.softAPdisconnect(true);
  g_softAp = false;
  g_softApName = "";
  g_portalLed = false;
  if (forBle || hasStoredSsid() || isConnected()) {
    WiFi.mode(WIFI_STA);
  } else {
    WiFi.mode(WIFI_OFF);
    delay(20);
    WiFi.mode(WIFI_STA);
  }
  Serial.printf("[wifi] SoftAP stopped%s\n", forBle ? " (BLE hold)" : "");
}

void startSoftApInternal(uint32_t durationMs, bool portalLed) {
  lynx::sync::AppLock _poolmanLock;
  if (g_holdSoftApForBle) {
    Serial.println(F("[wifi] SoftAP start deferred — BLE central active"));
    return;
  }
  g_softApUserExited = false;
  g_softApName = buildSoftApSsid();
  g_softApDeadlineMs = millis() + durationMs;
  g_portalLed = portalLed;
  if (portalLed) {
    g_ledForcedOff = false;
    g_ledMode = LedMode::SoftApActive;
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

void armUserButtonIfDue() {
  lynx::sync::AppLock _poolmanLock;
  if (g_userBtnArmed) {
    return;
  }
  if ((int32_t)(millis() - g_userBtnArmAtMs) < 0) {
    return;
  }
  // Steals UART0 RX (GPIO44) from CP210x — only after Admin factory window.
  pinMode(LYNX_USER_BUTTON_PIN, INPUT_PULLDOWN);
  g_userBtnArmed = true;
  Serial.println(F("[wifi] RXD0 SoftAP button armed (factory UART window ended)"));
}

void handleButton() {
  lynx::sync::AppLock _poolmanLock;
  armUserButtonIfDue();
  if (!g_userBtnArmed) {
    return;
  }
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
  lynx::sync::AppLock _poolmanLock;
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
  lynx::sync::AppLock _poolmanLock;
  pinMode(LYNX_STATUS_LED_PIN, OUTPUT);
  setStatusLedRaw(false);
  // Do NOT pinMode RXD0 yet — factory_console needs UART0 RX for CP210x
  // FACTORY_SET after Admin Web Serial flash. Button arms after the window.
  g_userBtnArmed = false;
  g_userBtnArmAtMs = millis() + LYNX_FACTORY_UART_WINDOW_MS;

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  g_started = true;
  g_ledMode = LedMode::Off;
  return true;
}

bool hasStoredSsid() {
  lynx::sync::AppLock _poolmanLock;
  String ssid;
  return nvs::getWifiSsid(ssid) && ssid.length() > 0;
}

bool connectFromNvs(uint32_t timeoutMs) {
  lynx::sync::AppLock _poolmanLock;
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
    // SoftAP later — give BLE exclusive radio time for GATT connect first.
    g_softApDeferUntilMs = millis() + LYNX_BLE_SOFTAP_DEFER_MS;
    Serial.printf("[wifi] no SSID in NVS — SoftAP deferred %lums for BLE\n",
                  (unsigned long)LYNX_BLE_SOFTAP_DEFER_MS);
    return false;
  }
  nvs::getWifiPass(pass);

  Serial.printf("[wifi] connecting ssid=%s\n", ssid.c_str());
  g_ledForcedOff = false;
  g_ledMode = LedMode::ConnectingWifi;
  WiFi.begin(ssid.c_str(), pass.c_str());

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    g_ledMode = resolveLedMode();
    applyLedMode();
    delay(50);
    yield();
  }

  const bool ok = WiFi.status() == WL_CONNECTED;
  if (ok) {
    // STA up — SoftAP on the same radio (AP+STA) drops home Wi‑Fi on ESP32-S3.
    if (g_softAp) {
      Serial.println(F("[wifi] STA up — stopping SoftAP"));
      stopSoftApInternal();
    }
    g_ledForcedOff = false;
    g_ledMode = resolveLedMode();
    applyLedMode();
    Serial.printf("[wifi] ok ip=%s rssi=%d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else if (ssid.length() > 0) {
    // Creds exist: keep trying STA in loop(). Do NOT raise SoftAP — AP+STA after a
    // brief join often looks like "connected then drops" and kills cmd/state sync.
    Serial.println(F("[wifi] connect failed — will retry STA (SoftAP only via button / no creds)"));
    g_ledMode = LedMode::ConnectingWifi;
    applyLedMode();
  } else {
    Serial.println(F("[wifi] connect failed — SoftAP + BLE still available"));
    startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
    g_ledMode = resolveLedMode();
    applyLedMode();
  }
  return ok;
}

bool isConnected() {
  lynx::sync::AppLock _poolmanLock;
  return WiFi.status() == WL_CONNECTED;
}

bool softApActive() { return g_softAp; }

void startSoftAp(uint32_t durationMs, bool portalLed) {
  lynx::sync::AppLock _poolmanLock;
  startSoftApInternal(durationMs, portalLed);
}

void stopSoftAp() { stopSoftApInternal(); }

void holdSoftApForBle(bool hold) {
  lynx::sync::AppLock _poolmanLock;
  if (hold == g_holdSoftApForBle) {
    return;
  }
  g_holdSoftApForBle = hold;
  Serial.printf("[wifi] SoftAP BLE hold=%d\n", hold ? 1 : 0);
  if (hold) {
    // Cancel deferred SoftAP start while BLE needs the radio for GAP/GATT.
    g_softApDeferUntilMs = 0;
    if (g_softAp) {
      Serial.println(F("[wifi] SoftAP paused for BLE advertise/connect"));
      stopSoftApInternal(/*forBle=*/true);
    }
    return;
  }
  // Resume SoftAP when BLE session ends and device still needs Wi‑Fi setup.
  if (!hasStoredSsid() && !g_softAp && !g_softApUserExited) {
    Serial.println(F("[wifi] SoftAP resume after BLE hold released"));
    startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
  }
}

bool softApHeldForBle() { return g_holdSoftApForBle; }

void preferBleAdvertiseWindow() {
  lynx::sync::AppLock _poolmanLock;
  if (g_softAp) {
    Serial.println(F("[wifi] SoftAP stopped for BLE GAP advertise window"));
    stopSoftApInternal(/*forBle=*/true);
  }
  if (!hasStoredSsid() && !g_softApUserExited) {
    g_softApDeferUntilMs = millis() + LYNX_BLE_SOFTAP_DEFER_MS;
    Serial.printf("[wifi] SoftAP re-deferred %lums for BLE advertise\n",
                  (unsigned long)LYNX_BLE_SOFTAP_DEFER_MS);
  }
}

String softApSsid() { return g_softApName; }

String connectionStatusWire() {
  lynx::sync::AppLock _poolmanLock;
  switch (resolveLedMode()) {
    case LedMode::SoftApActive:
      return F("softap_active");
    case LedMode::ConnectingWifi:
      return F("connecting_wifi");
    case LedMode::WifiConnected:
      return F("wifi_connected");
    case LedMode::ConnectingServer:
      return F("connecting_server");
    case LedMode::ServerConnected:
      return F("connected_server");
    case LedMode::Off:
    default:
      return F("not_connected");
  }
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  handleButton();
  serviceSoftAp();

  const bool staUp = isConnected();
  if (g_hadStaLink && !staUp) {
    http_api::clearServerLink();
  }
  g_hadStaLink = staUp;

  if (staUp) {
    // Never keep SoftAP while home STA is up — AP+STA starves HTTPS cmd/state.
    if (g_softAp) {
      Serial.println(F("[wifi] STA connected — disabling SoftAP"));
      stopSoftApInternal();
    }
  } else if (hasStoredSsid() && !g_softAp) {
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
  } else if (!hasStoredSsid() && !g_softAp && !g_softApUserExited && !g_holdSoftApForBle) {
    const uint32_t now = millis();
    // Honor BLE-first SoftAP defer after missing-creds boot.
    if (g_softApDeferUntilMs != 0 && (int32_t)(now - g_softApDeferUntilMs) < 0) {
      // Still waiting for BLE window.
    } else {
      if (g_softApDeferUntilMs != 0) {
        Serial.println(F("[wifi] SoftAP defer elapsed — starting portal"));
        g_softApDeferUntilMs = 0;
      }
      startSoftApInternal(LYNX_SOFTAP_DURATION_MS, /*portalLed=*/true);
    }
  }

  g_ledMode = resolveLedMode();
  applyLedMode();
}

}  // namespace wifi
}  // namespace lynx
