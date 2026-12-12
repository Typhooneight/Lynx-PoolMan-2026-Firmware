#include "nvs_store.h"

#include <Preferences.h>

#include "config.h"

namespace lynx {
namespace nvs {
namespace {

Preferences g_prefs;
bool g_ready = false;

constexpr const char* kNs = "lynx_pm";

}  // namespace

bool begin() {
  if (!g_prefs.begin(kNs, false)) {
    Serial.println(F("[nvs] Preferences begin failed"));
    return false;
  }
  if (!g_prefs.isKey("api_base")) {
    g_prefs.putString("api_base", LYNX_DEFAULT_API_BASE);
  }
  if (!g_prefs.isKey("pump_mode")) {
    g_prefs.putUChar("pump_mode", 0);
  }
  if (!g_prefs.isKey("solar_mode")) {
    g_prefs.putUChar("solar_mode", 0);
  }
  if (!g_prefs.isKey("light_on")) {
    g_prefs.putBool("light_on", false);
  }
  if (!g_prefs.isKey("light_lvl")) {
    g_prefs.putUChar("light_lvl", 100);
  }
  g_ready = true;
  return true;
}

void factoryResetKeepIdentity() {
  if (!g_ready) {
    return;
  }
  const String serial = g_prefs.getString("serial", "");
  const String deviceId = g_prefs.getString("device_id", "");
  g_prefs.clear();
  if (serial.length()) {
    g_prefs.putString("serial", serial);
  }
  if (deviceId.length()) {
    g_prefs.putString("device_id", deviceId);
  }
  g_prefs.putString("api_base", LYNX_DEFAULT_API_BASE);
  g_prefs.putUChar("pump_mode", 0);
  g_prefs.putUChar("solar_mode", 0);
  g_prefs.putBool("light_on", false);
  g_prefs.putUChar("light_lvl", 100);
}

bool getSerial(String& out) {
  out = g_prefs.getString("serial", "");
  return out.length() > 0;
}

bool setSerial(const String& serial) {
  g_prefs.putString("serial", serial);
  return true;
}

bool getDeviceId(String& out) {
  out = g_prefs.getString("device_id", "");
  return out.length() > 0;
}

bool setDeviceId(const String& deviceId) {
  g_prefs.putString("device_id", deviceId);
  return true;
}

bool getDeviceToken(String& out) {
  out = g_prefs.getString("device_token", "");
  return out.length() > 0;
}

bool setDeviceToken(const String& token) {
  g_prefs.putString("device_token", token);
  g_prefs.remove("claim_secret");
  return true;
}

void clearDeviceToken() {
  g_prefs.remove("device_token");
}

bool getClaimSecret(String& out) {
  out = g_prefs.getString("claim_secret", "");
  return out.length() > 0;
}

bool setClaimSecret(const String& secret) {
  g_prefs.putString("claim_secret", secret);
  return true;
}

void clearClaimSecret() {
  g_prefs.remove("claim_secret");
}

bool getWifiSsid(String& out) {
  out = g_prefs.getString("wifi_ssid", "");
  return out.length() > 0;
}

bool getWifiPass(String& out) {
  out = g_prefs.getString("wifi_pass", "");
  return out.length() > 0;
}

bool setWifi(const String& ssid, const String& pass) {
  g_prefs.putString("wifi_ssid", ssid);
  g_prefs.putString("wifi_pass", pass);
  return true;
}

void clearWifi() {
  g_prefs.remove("wifi_ssid");
  g_prefs.remove("wifi_pass");
}

bool getApiBase(String& out) {
  out = g_prefs.getString("api_base", LYNX_DEFAULT_API_BASE);
  if (out.length() == 0) {
    out = LYNX_DEFAULT_API_BASE;
  }
  return true;
}

bool setApiBase(const String& base) {
  g_prefs.putString("api_base", base);
  return true;
}

bool getOwnerBound() {
  return g_prefs.getBool("owner_bound", false);
}

void setOwnerBound(bool bound) {
  g_prefs.putBool("owner_bound", bound);
}

bool getDisplayName(String& out) {
  out = g_prefs.getString("disp_name", "");
  return out.length() > 0;
}

bool setDisplayName(const String& name) {
  g_prefs.putString("disp_name", name);
  return true;
}

bool getLocation(String& out) {
  out = g_prefs.getString("location", "");
  return out.length() > 0;
}

bool setLocation(const String& location) {
  g_prefs.putString("location", location);
  return true;
}

bool loadLastState(uint8_t& pumpMode, uint8_t& solarMode, bool& lightOn, uint8_t& lightLevel) {
  pumpMode = g_prefs.getUChar("pump_mode", 0);
  solarMode = g_prefs.getUChar("solar_mode", 0);
  lightOn = g_prefs.getBool("light_on", false);
  lightLevel = g_prefs.getUChar("light_lvl", 100);
  return true;
}

bool saveLastState(uint8_t pumpMode, uint8_t solarMode, bool lightOn, uint8_t lightLevel) {
  g_prefs.putUChar("pump_mode", pumpMode);
  g_prefs.putUChar("solar_mode", solarMode);
  g_prefs.putBool("light_on", lightOn);
  g_prefs.putUChar("light_lvl", lightLevel);
  return true;
}

}  // namespace nvs
}  // namespace lynx
