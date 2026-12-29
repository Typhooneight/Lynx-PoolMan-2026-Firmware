#include "ble_provisioner.h"

#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <WiFi.h>

#include "ble_gatt_uuids.h"
#include "config.h"
#include "factory_store.h"
#include "nvs_store.h"
#include "rtc_clock.h"
#include "wifi_manager.h"
#include "poolman_sync.h"

namespace lynx {
namespace ble {
namespace {

NimBLEServer* g_server = nullptr;
NimBLECharacteristic* g_statusChar = nullptr;
NimBLECharacteristic* g_infoChar = nullptr;
NimBLECharacteristic* g_factoryChar = nullptr;
bool g_started = false;
bool g_provisionReceived = false;
String g_advName;
String g_provisioningState = "ready";  // idle|ready|joining|done|error
uint32_t g_lastStatusNotifyMs = 0;
/** Restart after provision write — deferred out of NimBLE callback. */
bool g_restartPending = false;
uint32_t g_restartAtMs = 0;

bool hasStoredWifi() {
  lynx::sync::AppLock _poolmanLock;
  String ssid;
  return nvs::getWifiSsid(ssid) && ssid.length() > 0;
}

String extractQrPayload(JsonDocument& doc) {
  lynx::sync::AppLock _poolmanLock;
  if (!doc["qr_payload"].isNull()) {
    return doc["qr_payload"].as<String>();
  }
  if (!doc["claim"].isNull()) {
    if (!doc["claim"]["qr_payload"].isNull()) {
      return doc["claim"]["qr_payload"].as<String>();
    }
    if (!doc["claim"]["qr_url"].isNull()) {
      return doc["claim"]["qr_url"].as<String>();
    }
  }
  if (!doc["qr_url"].isNull()) {
    return doc["qr_url"].as<String>();
  }
  return String();
}

bool isReleaseOp(const String& op) {
  lynx::sync::AppLock _poolmanLock;
  return op.equalsIgnoreCase("release") || op.equalsIgnoreCase("release_ownership") ||
         op.equalsIgnoreCase("clear_owner");
}

/** iOS historically sent `action`; firmware contract uses `op`. Accept both. */
String extractOp(JsonDocument& doc) {
  lynx::sync::AppLock _poolmanLock;
  if (!doc["op"].isNull()) {
    return doc["op"].as<String>();
  }
  if (!doc["action"].isNull()) {
    return doc["action"].as<String>();
  }
  return String();
}

String buildFactoryJson() {
  lynx::sync::AppLock _poolmanLock;
  JsonDocument doc;
  String serial;
  factory::getSerial(serial);
  doc["serial"] = serial;
  String qr;
  factory::getQrPayload(qr);
  doc["qr_payload"] = qr;
  // Legacy alias for older Admin / tooling paths.
  doc["qr_url"] = qr;
  String deviceId;
  factory::getDeviceId(deviceId);
  doc["device_id"] = deviceId;
  factory::TouchCal cal{};
  doc["has_cal"] = factory::loadTouch(cal) && cal.valid;
  doc["fw"] = LYNX_FIRMWARE_VERSION;
  String name;
  nvs::getDisplayName(name);
  doc["name"] = name;
  String out;
  serializeJson(doc, out);
  return out;
}

String last4Suffix() {
  lynx::sync::AppLock _poolmanLock;
  String serial;
  if (factory::getSerial(serial) && serial.length() >= 4) {
    // Prefer last 4 alphanumeric (matches Ace Host / iOS BLEGattUUIDs.last4).
    String alnum;
    for (size_t i = 0; i < serial.length(); ++i) {
      const char c = serial.charAt(i);
      if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) {
        alnum += (char)((c >= 'a' && c <= 'z') ? (c - 'a' + 'A') : c);
      }
    }
    if (alnum.length() >= 4) {
      const String last4 = alnum.substring(alnum.length() - 4);
      Serial.printf("[ble] GAP last4 from factory serial=%s → %s\n", serial.c_str(),
                    last4.c_str());
      return last4;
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
      const String last4 = hex.substring(hex.length() - 4);
      Serial.printf("[ble] GAP last4 from device_id (no serial) → %s\n", last4.c_str());
      return last4;
    }
  }
  uint64_t mac = ESP.getEfuseMac();
  char buf[5];
  snprintf(buf, sizeof(buf), "%04X", (unsigned)(mac & 0xffff));
  Serial.printf("[ble] GAP last4 from MAC fallback → %s (factory serial missing)\n", buf);
  return String(buf);
}

void startGapAdvertising() {
  lynx::sync::AppLock _poolmanLock;
  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  if (!adv) {
    return;
  }

  // Primary ADV: flags + 128-bit service UUID (fits 31B; enables iOS service filter).
  // Scan response: Complete Local Name "Lynx PoolMan-XXXX" (17B name → 19B AD —
  // does not fit beside the UUID in the primary packet).
  NimBLEAdvertisementData advData;
  advData.setFlags(ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT);
  advData.setCompleteServices(NimBLEUUID(LYNX_BLE_SERVICE_UUID));
  adv->setAdvertisementData(advData);

  NimBLEAdvertisementData scanData;
  scanData.setName(std::string(g_advName.c_str()));
  adv->setScanResponseData(scanData);
  adv->setScanResponse(true);

  // Fast intervals while awaiting iOS discovery (units of 0.625 ms).
  adv->setMinInterval(32);   // 20 ms
  adv->setMaxInterval(96);   // 60 ms

  adv->start();
}

String buildStatusJson() {
  lynx::sync::AppLock _poolmanLock;
  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  String serial;
  nvs::getSerial(serial);
  doc["serial"] = serial;
  String deviceId;
  nvs::getDeviceId(deviceId);
  doc["device_id"] = deviceId;
  doc["device_type"] = LYNX_DEVICE_TYPE;
  doc["fw"] = LYNX_FIRMWARE_VERSION;
  String ssid;
  doc["has_wifi"] = nvs::getWifiSsid(ssid) && ssid.length() > 0;
  doc["wifi_connected"] = WiFi.status() == WL_CONNECTED;
  String token;
  doc["has_token"] = nvs::getDeviceToken(token) && token.length() > 0;
  doc["owner_bound"] = nvs::getOwnerBound();
  doc["has_qr"] = factory::hasProvisioningQr();
  doc["connection_status"] = wifi::connectionStatusWire();
  doc["provisioning"] = g_provisioningState;
  String out;
  serializeJson(doc, out);
  return out;
}

String buildInfoJson() {
  lynx::sync::AppLock _poolmanLock;
  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  String serial;
  nvs::getSerial(serial);
  doc["serial"] = serial;
  String deviceId;
  nvs::getDeviceId(deviceId);
  doc["device_id"] = deviceId;
  doc["device_type"] = LYNX_DEVICE_TYPE;
  doc["fw"] = LYNX_FIRMWARE_VERSION;
  doc["hw"] = LYNX_HW_REVISION;
  String name;
  nvs::getDisplayName(name);
  doc["name"] = name;
  String location;
  nvs::getLocation(location);
  doc["location"] = location;
  String timezone;
  nvs::getTimezone(timezone);
  doc["timezone"] = timezone;
  doc["connection_status"] = wifi::connectionStatusWire();
  doc["owner_bound"] = nvs::getOwnerBound();
  String out;
  serializeJson(doc, out);
  return out;
}

void notifyStatus() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_statusChar) {
    return;
  }
  const String json = buildStatusJson();
  g_statusChar->setValue(json.c_str());
  g_statusChar->notify();
}

void applyFactoryIdentity(JsonDocument& doc) {
  lynx::sync::AppLock _poolmanLock;
  if (!doc["serial"].isNull()) {
    const String serial = doc["serial"].as<String>();
    if (serial.length() > 0 && !factory::setSerialIfEmpty(serial)) {
      String existing;
      if (!(factory::getSerial(existing) && existing.equalsIgnoreCase(serial))) {
        Serial.println(F("[ble] factory serial locked/invalid"));
      }
    }
  }

  const String qr = extractQrPayload(doc);
  if (qr.length() > 0) {
    factory::setQrPayload(qr);
  }

  if (!doc["device_id"].isNull()) {
    const String id = doc["device_id"].as<String>();
    if (id.length() > 0) {
      factory::setDeviceIdIfEmpty(id);
      nvs::setDeviceId(id);
    }
  }

  if (!doc["name"].isNull()) {
    const String name = doc["name"].as<String>();
    if (name.length() > 0) {
      nvs::setDisplayName(name);
    }
  } else if (!doc["display_name"].isNull()) {
    const String name = doc["display_name"].as<String>();
    if (name.length() > 0) {
      nvs::setDisplayName(name);
    }
  }

  nvs::ensureDefaultDisplayName();
}

class ProvisionCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic) override {
    lynx::sync::AppLock _poolmanLock;
    const std::string value = characteristic->getValue();
    if (value.empty()) {
      g_provisioningState = "error";
      notifyStatus();
      return;
    }

    JsonDocument doc;
    if (deserializeJson(doc, value.c_str())) {
      Serial.println(F("[ble] provision JSON parse error"));
      g_provisioningState = "error";
      notifyStatus();
      return;
    }

    const String op = extractOp(doc);
    if (isReleaseOp(op)) {
      const String qr = extractQrPayload(doc);
      if (qr.length() > 0) {
        nvs::clearOwnership(&qr);
      } else {
        nvs::clearOwnership(nullptr);
      }
      g_provisioningState = "ready";
      g_provisionReceived = false;
      if (g_infoChar) {
        g_infoChar->setValue(buildInfoJson().c_str());
      }
      if (g_factoryChar) {
        g_factoryChar->setValue(buildFactoryJson().c_str());
      }
      notifyStatus();
      Serial.println(F("[ble] ownership released — serial+QR kept"));
      return;
    }

    const String ssid = doc["wifi_ssid"] | "";
    const String pass = doc["wifi_password"] | "";
    if (ssid.length() == 0) {
      Serial.println(F("[ble] provision missing wifi_ssid"));
      g_provisioningState = "error";
      notifyStatus();
      return;
    }

    g_provisioningState = "joining";
    notifyStatus();

    nvs::setWifi(ssid, pass);

    if (!doc["device_token"].isNull()) {
      const String token = doc["device_token"].as<String>();
      if (token.length() > 0) {
        nvs::setDeviceToken(token);
        nvs::setOwnerBound(true);
      }
    }
    if (!doc["api_base"].isNull()) {
      const String base = doc["api_base"].as<String>();
      if (base.length() > 0) {
        nvs::setApiBase(base);
      }
    }
    if (!doc["device_id"].isNull()) {
      const String id = doc["device_id"].as<String>();
      if (id.length() > 0) {
        String existing;
        if (!nvs::getDeviceId(existing) || existing.length() == 0 ||
            existing.equalsIgnoreCase(id)) {
          nvs::setDeviceId(id);
        } else {
          Serial.println(F("[ble] device_id mismatch — ignored"));
        }
      }
    }
    if (!doc["serial"].isNull()) {
      const String serial = doc["serial"].as<String>();
      if (serial.length() > 0) {
        // Write-once into factory partition (no-op if already set to another value).
        factory::setSerialIfEmpty(serial);
      }
    }
    // Optional opaque QR on provision path (usually already in factory NVS).
    const String qr = extractQrPayload(doc);
    if (qr.length() > 0) {
      factory::setQrPayload(qr);
    }
    if (!doc["name"].isNull()) {
      const String name = doc["name"].as<String>();
      if (name.length() > 0) {
        nvs::setDisplayName(name);
      } else {
        nvs::ensureDefaultDisplayName();
      }
    } else if (!doc["display_name"].isNull()) {
      const String name = doc["display_name"].as<String>();
      if (name.length() > 0) {
        nvs::setDisplayName(name);
      } else {
        nvs::ensureDefaultDisplayName();
      }
    } else {
      nvs::ensureDefaultDisplayName();
    }
    if (!doc["location"].isNull()) {
      nvs::setLocation(doc["location"].as<String>());
    }
    if (!doc["timezone"].isNull()) {
      const String tz = doc["timezone"].as<String>();
      if (tz.length() > 0) {
        rtc_clock::applyTimezone(tz, /*persist=*/true);
      }
    } else if (!doc["tz"].isNull()) {
      const String tz = doc["tz"].as<String>();
      if (tz.length() > 0) {
        rtc_clock::applyTimezone(tz, /*persist=*/true);
      }
    }

    g_provisionReceived = true;
    g_provisioningState = "done";
    notifyStatus();
    // Defer reboot so the ATT write response + status notify can leave the stack.
    g_restartPending = true;
    g_restartAtMs = millis() + 900;
    Serial.printf("[ble] provision stored ssid=%s — reboot in 900ms\n", ssid.c_str());
  }
};

class FactoryCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic) override {
    lynx::sync::AppLock _poolmanLock;
    const std::string value = characteristic->getValue();
    if (value.empty()) {
      Serial.println(F("[ble] factory write empty"));
      return;
    }

    JsonDocument doc;
    if (deserializeJson(doc, value.c_str())) {
      Serial.println(F("[ble] factory JSON parse error"));
      return;
    }

    const String op = extractOp(doc);
    if (isReleaseOp(op)) {
      const String qr = extractQrPayload(doc);
      if (qr.length() > 0) {
        nvs::clearOwnership(&qr);
      } else {
        nvs::clearOwnership(nullptr);
      }
      g_provisioningState = "ready";
      Serial.println(F("[ble] factory release — ownership cleared"));
    } else {
      applyFactoryIdentity(doc);
      Serial.println(F("[ble] factory identity stored (nvs_fact)"));
    }

    if (g_factoryChar) {
      g_factoryChar->setValue(buildFactoryJson().c_str());
    }
    if (g_infoChar) {
      g_infoChar->setValue(buildInfoJson().c_str());
    }
    notifyStatus();
  }

  void onRead(NimBLECharacteristic* characteristic) override {
    lynx::sync::AppLock _poolmanLock;
    characteristic->setValue(buildFactoryJson().c_str());
  }
};

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server) override {
    lynx::sync::AppLock _poolmanLock;
    (void)server;
    Serial.println(F("[ble] central connected"));
    // SoftAP + BLE on the same radio drops GATT connects on ESP32-S3.
    wifi::holdSoftApForBle(true);
    g_provisioningState = "ready";
    notifyStatus();
  }

  void onDisconnect(NimBLEServer* server) override {
    lynx::sync::AppLock _poolmanLock;
    (void)server;
    Serial.println(F("[ble] central disconnected — advertising"));
    if (!g_restartPending) {
      wifi::holdSoftApForBle(false);
    }
    startGapAdvertising();
  }
};

ProvisionCallbacks g_provisionCbs;
FactoryCallbacks g_factoryCbs;
ServerCallbacks g_serverCbs;

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  // GAP name = product label + last4 serial, e.g. Lynx PoolMan-EGQW (not Lynx-EGQW).
  g_advName = String(LYNX_PRODUCT_LABEL) + "-" + last4Suffix();

  // SoftAP on the same radio starves GAP advertising (phone never sees us).
  // Missing-creds SoftAP is deferred in wifi::connectFromNvs; also clear any
  // SoftAP that came up from a failed STA join before NimBLE init.
  if (wifi::softApActive() || !hasStoredWifi()) {
    Serial.println(F("[ble] preferring SoftAP-off window for GAP advertise"));
    wifi::preferBleAdvertiseWindow();
  }

  NimBLEDevice::init(g_advName.c_str());
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);
  // iOS provision JSON is typically 300–500+ bytes; default ATT MTU 23 → 20B writes.
  NimBLEDevice::setMTU(517);

  g_server = NimBLEDevice::createServer();
  g_server->setCallbacks(&g_serverCbs);

  NimBLEService* service = g_server->createService(LYNX_BLE_SERVICE_UUID);

  g_statusChar = service->createCharacteristic(
      LYNX_BLE_CHAR_STATUS_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  g_statusChar->setValue(buildStatusJson().c_str());

  // WRITE (with response) only — CoreBluetooth prefers WRITE_NR when both are
  // advertised, and withoutResponse cannot fragment large credential JSON.
  NimBLECharacteristic* provisionChar = service->createCharacteristic(
      LYNX_BLE_CHAR_PROVISION_UUID, NIMBLE_PROPERTY::WRITE);
  provisionChar->setCallbacks(&g_provisionCbs);

  g_infoChar = service->createCharacteristic(LYNX_BLE_CHAR_INFO_UUID, NIMBLE_PROPERTY::READ);
  g_infoChar->setValue(buildInfoJson().c_str());

  g_factoryChar = service->createCharacteristic(
      LYNX_BLE_CHAR_FACTORY_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE);
  g_factoryChar->setCallbacks(&g_factoryCbs);
  g_factoryChar->setValue(buildFactoryJson().c_str());

  service->start();

  startGapAdvertising();

  g_started = true;
  g_restartPending = false;
  g_provisioningState = hasStoredWifi() ? "idle" : "ready";
  Serial.printf("[ble] advertising name=\"%s\" service=%s mtu=%u SoftAP=%s hold=%d\n",
                g_advName.c_str(), LYNX_BLE_SERVICE_UUID,
                (unsigned)NimBLEDevice::getMTU(),
                wifi::softApActive() ? wifi::softApSsid().c_str() : "(off)",
                wifi::softApHeldForBle() ? 1 : 0);
  return true;
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_started) {
    return;
  }
  if (g_restartPending && (int32_t)(millis() - g_restartAtMs) >= 0) {
    g_restartPending = false;
    Serial.println(F("[ble] rebooting into STA with provisioned Wi‑Fi"));
    ESP.restart();
  }

  // SoftAP mode changes can stall NimBLE advertising — kick GAP if idle.
  static bool s_wasSoftAp = false;
  const bool softAp = wifi::softApActive();
  if (softAp != s_wasSoftAp) {
    s_wasSoftAp = softAp;
    if (g_server && g_server->getConnectedCount() == 0) {
      Serial.println(F("[ble] SoftAP state changed — restart GAP advertise"));
      startGapAdvertising();
    }
  }

  const uint32_t now = millis();
  if (now - g_lastStatusNotifyMs >= 5000) {
    g_lastStatusNotifyMs = now;
    if (g_infoChar) {
      g_infoChar->setValue(buildInfoJson().c_str());
    }
    if (g_factoryChar) {
      g_factoryChar->setValue(buildFactoryJson().c_str());
    }
    if (g_statusChar) {
      g_statusChar->setValue(buildStatusJson().c_str());
    }
  }
}

bool provisionReceived() {
  lynx::sync::AppLock _poolmanLock;
  return g_provisionReceived;
}

String advertisedName() {
  lynx::sync::AppLock _poolmanLock;
  return g_advName;
}

}  // namespace ble
}  // namespace lynx
