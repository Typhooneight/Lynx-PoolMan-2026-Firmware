#include "ble_provisioner.h"

#include <ArduinoJson.h>
#include <NimBLEDevice.h>
#include <WiFi.h>

#include "ble_gatt_uuids.h"
#include "config.h"
#include "factory_store.h"
#include "nvs_store.h"
#include "wifi_manager.h"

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

bool hasStoredWifi() {
  String ssid;
  return nvs::getWifiSsid(ssid) && ssid.length() > 0;
}

String extractQrPayload(JsonDocument& doc) {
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
  return op.equalsIgnoreCase("release") || op.equalsIgnoreCase("release_ownership") ||
         op.equalsIgnoreCase("clear_owner");
}

String buildFactoryJson() {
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
  String serial;
  if (factory::getSerial(serial) && serial.length() >= 4) {
    // Prefer last 4 alphanumeric (matches Ace Host defaultDisplayName).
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

String buildStatusJson() {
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
  doc["connection_status"] = wifi::connectionStatusWire();
  doc["owner_bound"] = nvs::getOwnerBound();
  String out;
  serializeJson(doc, out);
  return out;
}

void notifyStatus() {
  if (!g_statusChar) {
    return;
  }
  const String json = buildStatusJson();
  g_statusChar->setValue(json.c_str());
  g_statusChar->notify();
}

void applyFactoryIdentity(JsonDocument& doc) {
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

    const String op = doc["op"] | "";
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

    g_provisionReceived = true;
    g_provisioningState = "done";
    notifyStatus();
    Serial.printf("[ble] provision stored ssid=%s — restarting into STA\n", ssid.c_str());
    delay(400);
    ESP.restart();
  }
};

class FactoryCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* characteristic) override {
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

    const String op = doc["op"] | "";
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
    characteristic->setValue(buildFactoryJson().c_str());
  }
};

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* server) override {
    (void)server;
    Serial.println(F("[ble] central connected"));
    g_provisioningState = "ready";
    notifyStatus();
  }

  void onDisconnect(NimBLEServer* server) override {
    (void)server;
    Serial.println(F("[ble] central disconnected — advertising"));
    NimBLEDevice::startAdvertising();
  }
};

ProvisionCallbacks g_provisionCbs;
FactoryCallbacks g_factoryCbs;
ServerCallbacks g_serverCbs;

}  // namespace

bool begin() {
  // GAP name = product label + last4 serial, e.g. Lynx PoolMan-EGQW (not Lynx-EGQW).
  g_advName = String(LYNX_PRODUCT_LABEL) + "-" + last4Suffix();
  NimBLEDevice::init(g_advName.c_str());
  NimBLEDevice::setPower(ESP_PWR_LVL_P9);

  g_server = NimBLEDevice::createServer();
  g_server->setCallbacks(&g_serverCbs);

  NimBLEService* service = g_server->createService(LYNX_BLE_SERVICE_UUID);

  g_statusChar = service->createCharacteristic(
      LYNX_BLE_CHAR_STATUS_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
  g_statusChar->setValue(buildStatusJson().c_str());

  NimBLECharacteristic* provisionChar = service->createCharacteristic(
      LYNX_BLE_CHAR_PROVISION_UUID,
      NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
  provisionChar->setCallbacks(&g_provisionCbs);

  g_infoChar = service->createCharacteristic(LYNX_BLE_CHAR_INFO_UUID, NIMBLE_PROPERTY::READ);
  g_infoChar->setValue(buildInfoJson().c_str());

  g_factoryChar = service->createCharacteristic(
      LYNX_BLE_CHAR_FACTORY_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE |
                                      NIMBLE_PROPERTY::WRITE_NR);
  g_factoryChar->setCallbacks(&g_factoryCbs);
  g_factoryChar->setValue(buildFactoryJson().c_str());

  service->start();

  NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
  adv->addServiceUUID(LYNX_BLE_SERVICE_UUID);
  adv->setName(g_advName.c_str());
  adv->setScanResponse(true);
  NimBLEDevice::startAdvertising();

  g_started = true;
  g_provisioningState = hasStoredWifi() ? "idle" : "ready";
  Serial.printf("[ble] advertising name=%s service=%s\n", g_advName.c_str(),
                LYNX_BLE_SERVICE_UUID);
  return true;
}

void loop() {
  if (!g_started) {
    return;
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
  return g_provisionReceived;
}

String advertisedName() {
  return g_advName;
}

}  // namespace ble
}  // namespace lynx
