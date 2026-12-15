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

/**
 * Remove Device / Ace Host release: clear owner binding, device token, claim
 * secret, and location. Keeps factory serial + QR payload (+ device_id) and
 * Wi‑Fi credentials. Reseeds display name to Lynx PoolMan-{last4}.
 * Optional qr_payload updates the durable factory QR (fresh claim after release).
 */
void clearOwnership(const String* freshQrPayload = nullptr);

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

/**
 * Default display name: `{LYNX_PRODUCT_LABEL}-{last4 alnum serial}`
 * e.g. Lynx PoolMan-A3F2. Does not overwrite an existing custom name unless
 * forceResetDisplayName() is used (ownership release).
 */
String defaultDisplayNameFromSerial(const String& serial);
bool ensureDefaultDisplayName();
/** Overwrite display name with product-label default (release / re-seed). */
bool forceDefaultDisplayName();

bool getLocation(String& out);
bool setLocation(const String& location);
void clearLocation();

/**
 * User timezone for local clock / DST (IANA id preferred, or POSIX TZ string).
 * Survives ownership clear; reseeds to LYNX_DEFAULT_TIMEZONE on factory reset.
 */
bool getTimezone(String& out);
bool setTimezone(const String& timezone);
void clearTimezone();

/** Last control snapshot for power-restore. Modes: 0=off, 1=on, 2=auto. */
bool loadLastState(uint8_t& pumpMode, uint8_t& solarMode, bool& lightOn, uint8_t& lightLevel);
bool saveLastState(uint8_t pumpMode, uint8_t solarMode, bool lightOn, uint8_t lightLevel);

}  // namespace nvs
}  // namespace lynx
