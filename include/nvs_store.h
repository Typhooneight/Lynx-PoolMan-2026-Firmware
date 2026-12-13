#pragma once
/**
 * ESP32 Preferences ("NVS") store for runtime Wi‑Fi, tokens, and last control state.
 * Serial / claim QR / touch cal live in factory_store (`nvs_fact` partition).
 * getSerial/setSerial are thin redirects to the factory write-once APIs.
 */

#include <Arduino.h>

namespace lynx {
namespace nvs {

bool begin();
void factoryResetKeepIdentity();

bool getSerial(String& out);
bool setSerial(const String& serial);

bool getDeviceId(String& out);
bool setDeviceId(const String& deviceId);

bool getDeviceToken(String& out);
bool setDeviceToken(const String& token);
void clearDeviceToken();

bool getClaimSecret(String& out);
bool setClaimSecret(const String& secret);
void clearClaimSecret();

bool getWifiSsid(String& out);
bool getWifiPass(String& out);
bool setWifi(const String& ssid, const String& pass);
void clearWifi();

bool getApiBase(String& out);
bool setApiBase(const String& base);

bool getOwnerBound();
void setOwnerBound(bool bound);

bool getDisplayName(String& out);
bool setDisplayName(const String& name);

bool getLocation(String& out);
bool setLocation(const String& location);

/** Last control snapshot for power-restore. Modes: 0=off, 1=on, 2=auto. */
bool loadLastState(uint8_t& pumpMode, uint8_t& solarMode, bool& lightOn, uint8_t& lightLevel);
bool saveLastState(uint8_t pumpMode, uint8_t solarMode, bool lightOn, uint8_t lightLevel);

}  // namespace nvs
}  // namespace lynx
