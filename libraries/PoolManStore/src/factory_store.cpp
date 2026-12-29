#include "factory_store.h"

#include <Preferences.h>
#include <nvs_flash.h>
#include "poolman_sync.h"

namespace lynx {
namespace factory {
namespace {

Preferences g_prefs;
bool g_ready = false;

/** Partition label — must match partitions/poolman_16MB.csv */
constexpr const char* kPartition = "nvs_fact";
/** Namespace inside the factory partition (not the runtime lynx_pm NS). */
constexpr const char* kNs = "factory";

constexpr const char* kSerialKey = "serial";
/** Preferred opaque provisioning QR payload (lynxdevices:claim:…). */
constexpr const char* kQrPayloadKey = "qr_payload";
/** Legacy claim URL key — read for migration; new writes go to qr_payload. */
constexpr const char* kQrLegacyKey = "qr_url";
constexpr const char* kDeviceIdKey = "device_id";
constexpr const char* kTouchKey = "touch5";
constexpr const char* kMigratedKey = "migrated";

bool initPartition() {
  lynx::sync::AppLock _poolmanLock;
  esp_err_t err = nvs_flash_init_partition(kPartition);
  if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
    Serial.printf("[factory] erasing %s (nvs reinit %s)\n", kPartition, esp_err_to_name(err));
    err = nvs_flash_erase_partition(kPartition);
    if (err != ESP_OK) {
      Serial.printf("[factory] erase failed: %s\n", esp_err_to_name(err));
      return false;
    }
    err = nvs_flash_init_partition(kPartition);
  }
  if (err != ESP_OK) {
    Serial.printf("[factory] nvs_flash_init_partition(%s) failed: %s\n", kPartition,
                  esp_err_to_name(err));
    return false;
  }
  return true;
}

String normalizeSerial(const String& in) {
  lynx::sync::AppLock _poolmanLock;
  String s = in;
  s.trim();
  s.toUpperCase();
  return s;
}

bool serialLooksValid(const String& serial) {
  lynx::sync::AppLock _poolmanLock;
  // Align with Ace Host SERIAL_RE: ^[A-Z0-9][A-Z0-9\-]{5,31}$
  if (serial.length() < 6 || serial.length() > 32) {
    return false;
  }
  const char c0 = serial.charAt(0);
  if (!((c0 >= 'A' && c0 <= 'Z') || (c0 >= '0' && c0 <= '9'))) {
    return false;
  }
  for (size_t i = 1; i < serial.length(); ++i) {
    const char c = serial.charAt(i);
    if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-')) {
      return false;
    }
  }
  return true;
}

bool qrPayloadLooksValid(const String& q) {
  lynx::sync::AppLock _poolmanLock;
  if (q.length() == 0 || q.length() > 480) {
    return false;
  }
  // Opaque Lynx Devices claim payload (preferred).
  if (q.startsWith("lynxdevices:claim:")) {
    // lynxdevices:claim:1:<uuid>:<secret> — at least 4 colon-separated segments.
    int colons = 0;
    for (size_t i = 0; i < q.length(); ++i) {
      if (q.charAt(i) == ':') {
        ++colons;
      }
    }
    return colons >= 4;
  }
  // Legacy https claim URL (transition).
  if (q.startsWith("https://") || q.startsWith("http://")) {
    return q.indexOf("/claim") >= 0 || q.indexOf("claim?") >= 0 || q.indexOf("c=") >= 0;
  }
  // Structured JSON companion {v,kind,device_id,claim_secret} — store as-is if short.
  if (q.startsWith("{") && q.indexOf("\"kind\"") >= 0 && q.indexOf("claim") >= 0) {
    return true;
  }
  return false;
}

void migrateLegacyQrKeyIfNeeded() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  const String modern = g_prefs.getString(kQrPayloadKey, "");
  if (modern.length() > 0) {
    return;
  }
  const String legacy = g_prefs.getString(kQrLegacyKey, "");
  if (legacy.length() == 0) {
    return;
  }
  if (g_prefs.putString(kQrPayloadKey, legacy) == legacy.length()) {
    g_prefs.remove(kQrLegacyKey);
    Serial.println(F("[factory] migrated qr_url → qr_payload"));
  }
}

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  if (g_ready) {
    return true;
  }
  if (!initPartition()) {
    return false;
  }
  if (!g_prefs.begin(kNs, false, kPartition)) {
    Serial.println(F("[factory] Preferences begin failed"));
    return false;
  }
  g_ready = true;
  migrateLegacyQrKeyIfNeeded();
  String serial;
  getSerial(serial);
  Serial.printf("[factory] ready partition=%s serial=%s\n", kPartition,
                serial.length() ? serial.c_str() : "(none)");
  return true;
}

bool getSerial(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = "";
  if (!g_ready) {
    return false;
  }
  out = g_prefs.getString(kSerialKey, "");
  return out.length() > 0;
}

bool hasSerial() {
  lynx::sync::AppLock _poolmanLock;
  String s;
  return getSerial(s);
}

bool setSerialIfEmpty(const String& serialIn) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return false;
  }
  const String serial = normalizeSerial(serialIn);
  if (!serialLooksValid(serial)) {
    Serial.println(F("[factory] setSerial rejected — invalid format"));
    return false;
  }
  String existing;
  if (getSerial(existing)) {
    if (existing.equalsIgnoreCase(serial)) {
      return true;
    }
    Serial.printf("[factory] serial locked as %s — refuse %s\n", existing.c_str(),
                  serial.c_str());
    return false;
  }
  const size_t n = g_prefs.putString(kSerialKey, serial);
  const bool ok = n == serial.length();
  Serial.printf("[factory] serial write-once %s → %s\n", ok ? "ok" : "fail", serial.c_str());
  return ok;
}

bool getQrPayload(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = "";
  if (!g_ready) {
    return false;
  }
  migrateLegacyQrKeyIfNeeded();
  out = g_prefs.getString(kQrPayloadKey, "");
  if (out.length() == 0) {
    out = g_prefs.getString(kQrLegacyKey, "");
  }
  return out.length() > 0;
}

bool setQrPayload(const String& qrIn) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return false;
  }
  String q = qrIn;
  q.trim();
  if (!qrPayloadLooksValid(q)) {
    Serial.println(F("[factory] setQrPayload rejected — empty, too long, or bad format"));
    return false;
  }
  const size_t n = g_prefs.putString(kQrPayloadKey, q);
  const bool ok = n == q.length();
  if (ok) {
    g_prefs.remove(kQrLegacyKey);
  }
  Serial.printf("[factory] qr_payload %s len=%u\n", ok ? "ok" : "fail", (unsigned)q.length());
  return ok;
}

bool getQrUrl(String& out) {
  lynx::sync::AppLock _poolmanLock;
  return getQrPayload(out);
}

bool setQrUrl(const String& qrUrl) {
  lynx::sync::AppLock _poolmanLock;
  return setQrPayload(qrUrl);
}

bool getProvisioningQr(String& out) {
  lynx::sync::AppLock _poolmanLock;
  // TFT / PP-18: encode this string as the on-screen provisioning QR.
  return getQrPayload(out);
}

bool hasProvisioningQr() {
  lynx::sync::AppLock _poolmanLock;
  String q;
  return getProvisioningQr(q);
}

bool loadProvisioningPayload(ProvisioningPayload& out) {
  lynx::sync::AppLock _poolmanLock;
  out = {};
  out.hasQr = false;
  getSerial(out.serial);
  getDeviceId(out.deviceId);
  out.hasQr = getProvisioningQr(out.qrPayload);
  return out.hasQr;
}

bool getDeviceId(String& out) {
  lynx::sync::AppLock _poolmanLock;
  out = "";
  if (!g_ready) {
    return false;
  }
  out = g_prefs.getString(kDeviceIdKey, "");
  return out.length() > 0;
}

bool setDeviceIdIfEmpty(const String& deviceId) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return false;
  }
  String id = deviceId;
  id.trim();
  id.toLowerCase();
  if (id.length() < 8) {
    return false;
  }
  String existing;
  if (getDeviceId(existing)) {
    if (existing.equalsIgnoreCase(id)) {
      return true;
    }
    Serial.println(F("[factory] device_id locked — refuse overwrite"));
    return false;
  }
  return g_prefs.putString(kDeviceIdKey, id) == id.length();
}

bool loadTouch(TouchCal& out) {
  lynx::sync::AppLock _poolmanLock;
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
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return false;
  }
  const size_t wrote = g_prefs.putBytes(kTouchKey, cal.data, sizeof(cal.data));
  const bool ok = wrote == sizeof(cal.data);
  Serial.printf("[factory] touch save %s {%u,%u,%u,%u,%u}\n", ok ? "ok" : "fail", cal.data[0],
                cal.data[1], cal.data[2], cal.data[3], cal.data[4]);
  return ok;
}

void clearTouch() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  g_prefs.remove(kTouchKey);
}

void migrateFromLegacyIfNeeded() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  if (g_prefs.getBool(kMigratedKey, false)) {
    migrateLegacyQrKeyIfNeeded();
    return;
  }

  // Serial / device_id from runtime namespace lynx_pm
  Preferences runtime;
  if (runtime.begin("lynx_pm", true)) {
    if (!hasSerial()) {
      const String serial = runtime.getString("serial", "");
      if (serial.length() > 0) {
        setSerialIfEmpty(serial);
        Serial.println(F("[factory] migrated serial from lynx_pm"));
      }
    }
    String factId;
    if (!getDeviceId(factId)) {
      const String id = runtime.getString("device_id", "");
      if (id.length() > 0) {
        setDeviceIdIfEmpty(id);
        Serial.println(F("[factory] migrated device_id from lynx_pm"));
      }
    }
    runtime.end();
  }

  // Touch cal from legacy lynx_hw (default NVS partition)
  Preferences hw;
  if (hw.begin("lynx_hw", true)) {
    TouchCal existing{};
    if (!loadTouch(existing)) {
      const size_t n = hw.getBytesLength("touch5");
      if (n == sizeof(existing.data)) {
        if (hw.getBytes("touch5", existing.data, sizeof(existing.data)) == sizeof(existing.data)) {
          existing.valid = true;
          saveTouch(existing);
          Serial.println(F("[factory] migrated touch cal from lynx_hw"));
        }
      }
    }
    hw.end();
  }

  migrateLegacyQrKeyIfNeeded();
  g_prefs.putBool(kMigratedKey, true);
}

}  // namespace factory
}  // namespace lynx
