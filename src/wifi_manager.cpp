#include "wifi_manager.h"

#include <WiFi.h>

#include "config.h"
#include "nvs_store.h"
#include "pins.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace lynx {
namespace wifi {
namespace {

bool g_started = false;
uint32_t g_userPressedAtMs = 0;
bool g_resetTriggered = false;
uint32_t g_lastReconnectMs = 0;

void setStatusLed(bool on) {
  digitalWrite(LYNX_STATUS_LED_PIN, on ? HIGH : LOW);
}

void signalResetAndRestart() {
  const uint32_t start = millis();
  bool on = false;
  while (millis() - start < LYNX_WIFI_RESET_SIGNAL_MS) {
    on = !on;
    setStatusLed(on);
    delay(80);
    yield();
  }
  setStatusLed(false);
  Serial.println(F("[wifi] Wi‑Fi reset complete — restarting"));
  ESP.restart();
}

}  // namespace

bool begin() {
  pinMode(LYNX_STATUS_LED_PIN, OUTPUT);
  setStatusLed(false);
  pinMode(LYNX_USER_BUTTON_PIN, INPUT_PULLUP);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  g_started = true;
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
    Serial.println(F("[wifi] no SSID in NVS — wait for BLE provision"));
    return false;
  }
  nvs::getWifiPass(pass);

  Serial.printf("[wifi] connecting ssid=%s\n", ssid.c_str());
  WiFi.begin(ssid.c_str(), pass.c_str());

  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    setStatusLed(((millis() / 250) % 2) == 0);
    delay(50);
    yield();
  }

  const bool ok = WiFi.status() == WL_CONNECTED;
  setStatusLed(ok);
  if (ok) {
    Serial.printf("[wifi] ok ip=%s rssi=%d\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  } else {
    Serial.println(F("[wifi] connect failed — BLE provision still available"));
  }
  return ok;
}

bool isConnected() {
  return WiFi.status() == WL_CONNECTED;
}

void loop() {
  handleResetButton();

  if (!hasStoredSsid()) {
    return;
  }
  if (isConnected()) {
    setStatusLed(true);
    return;
  }

  // Gentle reconnect if creds exist but link dropped.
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
  setStatusLed(((millis() / 400) % 2) == 0);
}

void handleResetButton() {
  const bool pressed = digitalRead(LYNX_USER_BUTTON_PIN) == LOW;
  if (pressed) {
    if (g_userPressedAtMs == 0) {
      g_userPressedAtMs = millis();
    } else if (!g_resetTriggered && (millis() - g_userPressedAtMs) >= LYNX_WIFI_RESET_HOLD_MS) {
      g_resetTriggered = true;
      Serial.println(F("[wifi] USER hold — clearing Wi‑Fi NVS"));
      nvs::clearWifi();
      signalResetAndRestart();
    }
  } else {
    g_userPressedAtMs = 0;
    g_resetTriggered = false;
  }
}

}  // namespace wifi
}  // namespace lynx
