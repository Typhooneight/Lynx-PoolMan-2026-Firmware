#include "nvs_store.h"

#include <Preferences.h>

#include "config.h"
#include "factory_store.h"
#include "poolman_sync.h"

namespace lynx {
namespace nvs {
namespace {

Preferences g_prefs;
bool g_ready = false;

constexpr const char* kNs = "lynx_pm";

String last4Alphanumeric(const String& serialIn) {
  lynx::sync::AppLock _poolmanLock;
  String alnum;
  alnum.reserve(serialIn.length());
  for (size_t i = 0; i < serialIn.length(); ++i) {
    const char c = serialIn.charAt(i);
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
      alnum += (char)((c >= 'a' && c <= 'z') ? (c - 'a' + 'A') : c);
    }
  }
  if (alnum.length() <= 4) {
    return alnum;
  }
  return alnum.substring(alnum.length() - 4);
}

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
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
  if (!g_prefs.isKey("timezone")) {
    g_prefs.putString("timezone", LYNX_DEFAULT_TIMEZONE);
  }
  g_ready = true;
  return true;
}

void factoryResetKeepIdentity() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  // Serial / factory device_id / QR live in nvs_fact and are not touched here.
  String deviceId;
  if (!factory::getDeviceId(deviceId) || deviceId.length() == 0) {
    deviceId = g_prefs.getString("device_id", "");
  }
  g_prefs.clear();
  if (deviceId.length()) {
    g_prefs.putString("device_id", deviceId);
  }
  g_prefs.putString("api_base", LYNX_DEFAULT_API_BASE);
  g_prefs.putString("timezone", LYNX_DEFAULT_TIMEZONE);
  g_prefs.putUChar("pump_mode", 0);
  g_prefs.putUChar("solar_mode", 0);
  g_prefs.putBool("light_on", false);
  g_prefs.putUChar("light_lvl", 100);
  forceDefaultDisplayName();
}

void clearOwnership(const String* freshQrPayload) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  clearDeviceToken();
  clearClaimSecret();
  setOwnerBound(false);
  clearLocation();
  forceDefaultDisplayName();
  if (freshQrPayload && freshQrPayload->length() > 0) {
    factory::setQrPayload(*freshQrPayload);
  }
  Serial.println(F("[nvs] ownership cleared — serial+QR kept (pre_provisioned)"));
}

bool getSerial(String& out) {
  lynx::sync::AppLock _poolmanLock;
  return factory::getSerial(out);
}

bool setSerial(const String& serial) {
  lynx::sync::AppLock _poolmanLock;
  const bool ok = factory::setSerialIfEmpty(serial);
  if (ok) {
    ensureDefaultDisplayName();
  }
  return ok;
}

bool getDeviceId(String& out) {
  lynx::sync::AppLock _poolmanLock;
  if (factory::getDeviceId(out) && out.length() > 0) {
    return true;
  }
  out = g_prefs.getString("device_id", "");
  return out.length() > 0;
}

bool setDeviceId(const String& deviceId) {
  lynx::sync::AppLock _poolmanLock;
  // Prefer durable factory write-once; also mirror into runtime for older paths.
  factory::setDeviceIdIfEmpty(deviceId);
  g_prefs.putString("device_id", deviceId);
  return true;
}

bool getDeviceToken(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("device_token", "");
  return out.length() > 0;
}

bool setDeviceToken(const String& token) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putString("device_token", token);
  g_prefs.remove("claim_secret");
  return true;
}

void clearDeviceToken() {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.remove("device_token");
}

bool getClaimSecret(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("claim_secret", "");
  return out.length() > 0;
}

bool setClaimSecret(const String& secret) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putString("claim_secret", secret);
  return true;
}

void clearClaimSecret() {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.remove("claim_secret");
}

bool getWifiSsid(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("wifi_ssid", "");
  return out.length() > 0;
}

bool getWifiPass(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("wifi_pass", "");
  return out.length() > 0;
}

bool setWifi(const String& ssid, const String& pass) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putString("wifi_ssid", ssid);
  g_prefs.putString("wifi_pass", pass);
  return true;
}

void clearWifi() {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.remove("wifi_ssid");
  g_prefs.remove("wifi_pass");
}

bool getApiBase(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("api_base", LYNX_DEFAULT_API_BASE);
  if (out.length() == 0) {
    out = LYNX_DEFAULT_API_BASE;
  }
  return true;
}

bool setApiBase(const String& base) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putString("api_base", base);
  return true;
}

bool getOwnerBound() {
  lynx::sync::AppLock _poolmanLock;
  return g_prefs.getBool("owner_bound", false);
}

void setOwnerBound(bool bound) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putBool("owner_bound", bound);
}

bool getDisplayName(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("disp_name", "");
  return out.length() > 0;
}

bool setDisplayName(const String& name) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putString("disp_name", name);
  return true;
}

String defaultDisplayNameFromSerial(const String& serialIn) {
  lynx::sync::AppLock _poolmanLock;
  const String last4 = last4Alphanumeric(serialIn);
  if (last4.length() == 0) {
    return String(LYNX_PRODUCT_LABEL);
  }
  return String(LYNX_PRODUCT_LABEL) + "-" + last4;
}

bool ensureDefaultDisplayName() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return false;
  }
  String existing;
  if (getDisplayName(existing) && existing.length() > 0) {
    // Upgrade legacy SoftAP-style default PoolMan-XXXX → Lynx PoolMan-XXXX.
    String serial;
    if (getSerial(serial) && serial.length() >= 4) {
      const String legacy = String(LYNX_PRODUCT_NAME) + "-" + last4Alphanumeric(serial);
      if (existing.equalsIgnoreCase(legacy)) {
        return forceDefaultDisplayName();
      }
    }
    return true;
  }
  return forceDefaultDisplayName();
}

bool forceDefaultDisplayName() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return false;
  }
  String serial;
  if (!getSerial(serial) || serial.length() < 4) {
    return false;
  }
  const String name = defaultDisplayNameFromSerial(serial);
  const bool ok = setDisplayName(name);
  if (ok) {
    Serial.printf("[nvs] default display name → %s\n", name.c_str());
  }
  return ok;
}

bool getLocation(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("location", "");
  return out.length() > 0;
}

bool setLocation(const String& location) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putString("location", location);
  return true;
}

void clearLocation() {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.remove("location");
}

bool getTimezone(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = g_prefs.getString("timezone", LYNX_DEFAULT_TIMEZONE);
  if (out.length() == 0) {
    out = LYNX_DEFAULT_TIMEZONE;
  }
  return out.length() > 0;
}

bool setTimezone(const String& timezone) {
  lynx::sync::AppLock _poolmanLock;
  String tz = timezone;
  tz.trim();
  if (tz.length() == 0) {
    tz = LYNX_DEFAULT_TIMEZONE;
  }
  g_prefs.putString("timezone", tz);
  return true;
}

void clearTimezone() {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.remove("timezone");
}

bool loadLastState(uint8_t& pumpMode, uint8_t& solarMode, bool& lightOn, uint8_t& lightLevel) {
  lynx::sync::AppLock _poolmanLock;
  pumpMode = g_prefs.getUChar("pump_mode", 0);
  solarMode = g_prefs.getUChar("solar_mode", 0);
  lightOn = g_prefs.getBool("light_on", false);
  lightLevel = g_prefs.getUChar("light_lvl", 100);
  return true;
}

bool saveLastState(uint8_t pumpMode, uint8_t solarMode, bool lightOn, uint8_t lightLevel) {
  lynx::sync::AppLock _poolmanLock;
  g_prefs.putUChar("pump_mode", pumpMode);
  g_prefs.putUChar("solar_mode", solarMode);
  g_prefs.putBool("light_on", lightOn);
  g_prefs.putUChar("light_lvl", lightLevel);
  return true;
}

}  // namespace nvs
}  // namespace lynx
