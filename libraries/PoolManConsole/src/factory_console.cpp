#include "factory_console.h"

#include <ArduinoJson.h>

#include "config.h"
#include "factory_store.h"
#include "nvs_store.h"
#include "poolman_runtime.h"
#include "poolman_sync.h"

namespace lynx {
namespace factory_console {
namespace {

String g_lineCdc;
String g_lineUart;
constexpr size_t kMaxLine = 640;

#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
/** USB CDC is `Serial`; CP210x Admin flash port is UART0 (`Serial0`). */
Stream& cdcPort() { return Serial; }
HardwareSerial& uartPort() { return Serial0; }
constexpr bool kDualPort = true;
#else
Stream& cdcPort() { return Serial; }
HardwareSerial& uartPort() { return Serial; }
constexpr bool kDualPort = false;
#endif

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

String snapshotJson() {
  lynx::sync::AppLock _poolmanLock;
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

void reply(Stream& out, const String& line) {
  lynx::sync::AppLock _poolmanLock;
  out.println(line);
  // Mirror to the other console so either USB cable shows the result.
  if (kDualPort) {
    if (&out == static_cast<Stream*>(&uartPort())) {
      cdcPort().println(line);
    } else {
      uartPort().println(line);
    }
  }
}

void handleGet(Stream& out) {
  lynx::sync::AppLock _poolmanLock;
  reply(out, String(F("FACTORY ")) + snapshotJson());
}

void handleSet(Stream& out, const String& jsonBody) {
  lynx::sync::AppLock _poolmanLock;
  JsonDocument doc;
  if (deserializeJson(doc, jsonBody)) {
    reply(out, F("FACTORY_ERR bad_json"));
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
    reply(out, String(F("FACTORY_OK ")) + snapshotJson());
    if (qr.length() > 0) {
      runtime::requestQrRefresh();
    }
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
        reply(out, F("FACTORY_ERR serial_locked"));
        ok = false;
      } else {
        reply(out, F("FACTORY_ERR serial_invalid"));
        ok = false;
      }
    }
  }

  const String qr = extractQrPayload(doc);
  if (ok && qr.length() > 0) {
    any = true;
    if (!factory::setQrPayload(qr)) {
      reply(out, F("FACTORY_ERR qr_invalid"));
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
        reply(out, F("FACTORY_ERR device_id_locked"));
        ok = false;
      } else {
        reply(out, F("FACTORY_ERR device_id_invalid"));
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
    reply(out, F("FACTORY_ERR empty"));
    return;
  }
  if (!ok) {
    return;
  }
  reply(out, String(F("FACTORY_OK ")) + snapshotJson());
  if (qr.length() > 0) {
    runtime::requestQrRefresh();
  }
}

void handleLine(Stream& out, String line) {
  lynx::sync::AppLock _poolmanLock;
  line.trim();
  if (line.length() == 0) {
    return;
  }
  if (line.equalsIgnoreCase("FACTORY_GET")) {
    handleGet(out);
    return;
  }
  if (line.startsWith("FACTORY_SET")) {
    String body = line.substring(strlen("FACTORY_SET"));
    body.trim();
    handleSet(out, body);
    return;
  }
}

void feedPort(Stream& port, String& lineBuf) {
  lynx::sync::AppLock _poolmanLock;
  while (port.available() > 0) {
    const char c = static_cast<char>(port.read());
    if (c == '\r') {
      continue;
    }
    if (c == '\n') {
      handleLine(port, lineBuf);
      lineBuf = "";
      continue;
    }
    if (lineBuf.length() < kMaxLine) {
      lineBuf += c;
    } else {
      lineBuf = "";
      reply(port, F("FACTORY_ERR line_too_long"));
      while (port.available() > 0) {
        const char d = static_cast<char>(port.read());
        if (d == '\n') {
          break;
        }
      }
    }
  }
}

}  // namespace

void begin() {
  lynx::sync::AppLock _poolmanLock;
  g_lineCdc.reserve(128);
  g_lineUart.reserve(128);
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
  // Admin Web Serial flashes via CP210x (UART0). Keep UART RX free until the
  // SoftAP button window arms (see wifi_manager) so FACTORY_SET reaches us.
  Serial0.begin(115200);
  Serial0.println(F("[factory_console] UART0 FACTORY_GET / FACTORY_SET ready (CP210x)"));
#endif
  Serial.println(F("[factory_console] USB FACTORY_GET / FACTORY_SET ready"));
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  feedPort(cdcPort(), g_lineCdc);
  if (kDualPort) {
    feedPort(uartPort(), g_lineUart);
  }
}

}  // namespace factory_console
}  // namespace lynx
