#include "factory_console.h"

#include <ArduinoJson.h>

#include "config.h"
#include "factory_store.h"
#include "nvs_store.h"

namespace lynx {
namespace factory_console {
namespace {

String g_line;
constexpr size_t kMaxLine = 640;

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

String snapshotJson() {
  JsonDocument doc;
  String serial;
  factory::getSerial(serial);
  doc["serial"] = serial;
  String qr;
  factory::getQrPayload(qr);
  doc["qr_payload"] = qr;
  doc["qr_url"] = qr;  // legacy alias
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

void handleGet() {
  Serial.print(F("FACTORY "));
  Serial.println(snapshotJson());
}

void handleSet(const String& jsonBody) {
  JsonDocument doc;
  if (deserializeJson(doc, jsonBody)) {
    Serial.println(F("FACTORY_ERR bad_json"));
    return;
  }

  bool any = false;
  bool ok = true;

  const String op = doc["op"] | "";
  if (op.equalsIgnoreCase("release") || op.equalsIgnoreCase("release_ownership") ||
      op.equalsIgnoreCase("clear_owner")) {
    const String qr = extractQrPayload(doc);
    if (qr.length() > 0) {
      nvs::clearOwnership(&qr);
    } else {
      nvs::clearOwnership(nullptr);
    }
    Serial.print(F("FACTORY_OK "));
    Serial.println(snapshotJson());
    return;
  }

  if (!doc["serial"].isNull()) {
    any = true;
    const String serial = doc["serial"].as<String>();
    if (!factory::setSerialIfEmpty(serial)) {
      String existing;
      if (factory::getSerial(existing) && existing.equalsIgnoreCase(serial)) {
        // idempotent ok
      } else if (factory::hasSerial()) {
        Serial.println(F("FACTORY_ERR serial_locked"));
        ok = false;
      } else {
        Serial.println(F("FACTORY_ERR serial_invalid"));
        ok = false;
      }
    }
  }

  const String qr = extractQrPayload(doc);
  if (ok && qr.length() > 0) {
    any = true;
    if (!factory::setQrPayload(qr)) {
      Serial.println(F("FACTORY_ERR qr_invalid"));
      ok = false;
    }
  }

  if (ok && !doc["device_id"].isNull()) {
    any = true;
    if (!factory::setDeviceIdIfEmpty(doc["device_id"].as<String>())) {
      String existing;
      if (factory::getDeviceId(existing) &&
          existing.equalsIgnoreCase(doc["device_id"].as<String>())) {
        // idempotent
      } else if (factory::getDeviceId(existing)) {
        Serial.println(F("FACTORY_ERR device_id_locked"));
        ok = false;
      } else {
        Serial.println(F("FACTORY_ERR device_id_invalid"));
        ok = false;
      }
    }
  }

  if (ok && !doc["name"].isNull()) {
    any = true;
    const String name = doc["name"].as<String>();
    if (name.length() > 0) {
      nvs::setDisplayName(name);
    }
  } else if (ok && !doc["display_name"].isNull()) {
    any = true;
    const String name = doc["display_name"].as<String>();
    if (name.length() > 0) {
      nvs::setDisplayName(name);
    }
  }

  if (ok) {
    nvs::ensureDefaultDisplayName();
  }

  if (!any) {
    Serial.println(F("FACTORY_ERR empty"));
    return;
  }
  if (!ok) {
    return;
  }
  Serial.print(F("FACTORY_OK "));
  Serial.println(snapshotJson());
}

void handleLine(String line) {
  line.trim();
  if (line.length() == 0) {
    return;
  }
  if (line.equalsIgnoreCase("FACTORY_GET")) {
    handleGet();
    return;
  }
  if (line.startsWith("FACTORY_SET")) {
    String body = line.substring(strlen("FACTORY_SET"));
    body.trim();
    handleSet(body);
    return;
  }
}

}  // namespace

void begin() {
  g_line.reserve(128);
  Serial.println(F("[factory_console] USB FACTORY_GET / FACTORY_SET ready"));
}

void loop() {
  while (Serial.available() > 0) {
    const char c = static_cast<char>(Serial.read());
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      handleLine(g_line);
      g_line = "";
      continue;
    }
    if (g_line.length() < kMaxLine) {
      g_line += c;
    } else {
      g_line = "";
      Serial.println(F("FACTORY_ERR line_too_long"));
      // drain until newline
      while (Serial.available() > 0) {
        const char d = static_cast<char>(Serial.read());
        if (d == '\n') {
          break;
        }
      }
    }
  }
}

}  // namespace factory_console
}  // namespace lynx
