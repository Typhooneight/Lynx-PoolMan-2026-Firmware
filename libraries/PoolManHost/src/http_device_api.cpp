#include "http_device_api.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "config.h"
#include "nvs_store.h"
#include "wifi_manager.h"
#include "poolman_sync.h"

namespace lynx {
namespace http_api {
namespace {

WiFiClientSecure g_tls;
bool g_insecureTls = true;
constexpr uint16_t kHttpTimeoutMs = 12000;

uint32_t g_lastServerSuccessMs = 0;
uint8_t g_inFlight = 0;
String g_lastPostedConnectionStatus;
uint32_t g_lastConnectionStatusPostMs = 0;

struct InFlightGuard {
  InFlightGuard() { ++g_inFlight; }
  ~InFlightGuard() {
    lynx::sync::AppLock _poolmanLock;
    if (g_inFlight > 0) {
      --g_inFlight;
    }
  }
};

void noteServerSuccess() { g_lastServerSuccessMs = millis(); }

String apiBase() {
  lynx::sync::AppLock _poolmanLock;
  String base;
  nvs::getApiBase(base);
  if (base.length() == 0) {
    base = LYNX_DEFAULT_API_BASE;
  }
  while (base.endsWith("/")) {
    base.remove(base.length() - 1);
  }
  if (base.endsWith("/api")) {
    base.remove(base.length() - 4);
  }
  base.replace(F("/lynx_led"), F("/lynxdevices"));
  return base;
}

bool identity(String& deviceId, String& token) {
  lynx::sync::AppLock _poolmanLock;
  if (!nvs::getDeviceId(deviceId) || deviceId.length() == 0) {
    return false;
  }
  if (!nvs::getDeviceToken(token) || token.length() == 0) {
    return false;
  }
  return true;
}

void applyAuth(HTTPClient& http, const String& deviceId, const String& token, bool withJsonBody) {
  lynx::sync::AppLock _poolmanLock;
  http.addHeader(F("Authorization"), String(F("Bearer ")) + token);
  http.addHeader(F("X-Device-Id"), deviceId);
  http.addHeader(F("X-Device-Token"), token);
  if (withJsonBody) {
    http.addHeader(F("Content-Type"), F("application/json"));
  }
  http.addHeader(F("Connection"), F("close"));
}

uint64_t nowMs() {
  lynx::sync::AppLock _poolmanLock;
  return (uint64_t)millis();
}

String buildStateJson(const pool::Snapshot& snap, bool heartbeat, const String& deviceId) {
  lynx::sync::AppLock _poolmanLock;
  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  doc["device_type"] = LYNX_DEVICE_TYPE;
  doc["ts"] = nowMs();
  doc["online"] = true;
  doc["firmware_version"] = LYNX_FIRMWARE_VERSION;
  doc["name"] = snap.name;
  doc["location"] = snap.location;
  doc["timezone"] = snap.timezone;

  JsonObject pump = doc["pump"].to<JsonObject>();
  pump["mode"] = pool::modeToString(snap.pumpMode);
  pump["running"] = snap.pumpRunning;

  JsonObject solar = doc["solar"].to<JsonObject>();
  solar["mode"] = pool::modeToString(snap.solarMode);
  solar["running"] = snap.solarRunning;

  JsonObject light = doc["light"].to<JsonObject>();
  light["on"] = snap.lightOn;
  light["level"] = snap.lightLevel;

  JsonObject temps = doc["temps"].to<JsonObject>();
  if (snap.tempPoolValid) {
    temps["pool_c"] = snap.tempPoolC;
  } else {
    temps["pool_c"] = nullptr;
  }
  if (snap.tempSolarValid) {
    temps["solar_c"] = snap.tempSolarC;
  } else {
    temps["solar_c"] = nullptr;
  }
  if (snap.tempRoofValid) {
    temps["roof_c"] = snap.tempRoofC;
  } else {
    temps["roof_c"] = nullptr;
  }
  if (snap.tempAmbientValid) {
    temps["ambient_c"] = snap.tempAmbientC;
  } else {
    temps["ambient_c"] = nullptr;
  }

  if (heartbeat) {
    doc["heartbeat"] = true;
  }

  // Ace Host LL-65 — optional connection_status on state (also dedicated endpoint).
  doc["connection_status"] = wifi::connectionStatusWire();

  String out;
  serializeJson(doc, out);
  return out;
}

void resetTls() {
  lynx::sync::AppLock _poolmanLock;
  g_tls.stop();
  if (g_insecureTls) {
    g_tls.setInsecure();
  }
}

bool beginRequest(HTTPClient& http, const String& url) {
  lynx::sync::AppLock _poolmanLock;
  resetTls();
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  if (!http.begin(g_tls, url)) {
    Serial.printf("[http] begin failed url=%s\n", url.c_str());
    return false;
  }
  return true;
}

void endRequest(HTTPClient& http) {
  lynx::sync::AppLock _poolmanLock;
  http.end();
  g_tls.stop();
}

bool isSuccess(int code) {
  lynx::sync::AppLock _poolmanLock;
  return code == 200 || code == 204;
}

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  resetTls();
  g_lastServerSuccessMs = 0;
  g_inFlight = 0;
  g_lastPostedConnectionStatus = "";
  g_lastConnectionStatusPostMs = 0;
  Serial.printf("[http] Ace Host client ready (insecure=%d)\n", g_insecureTls ? 1 : 0);
  Serial.printf("[http] api_base=%s\n", apiBase().c_str());
  return true;
}

bool hasDeviceIdentity() {
  lynx::sync::AppLock _poolmanLock;
  String deviceId;
  String token;
  return identity(deviceId, token);
}

ServerLink serverLink() {
  lynx::sync::AppLock _poolmanLock;
  if (!wifi::isConnected() || !hasDeviceIdentity()) {
    return ServerLink::None;
  }
  if (g_inFlight > 0) {
    return ServerLink::Connecting;
  }
  if (g_lastServerSuccessMs != 0 &&
      (millis() - g_lastServerSuccessMs) < LYNX_SERVER_LINK_HOLD_MS) {
    return ServerLink::Connected;
  }
  return ServerLink::Connecting;
}

void clearServerLink() {
  lynx::sync::AppLock _poolmanLock;
  g_lastServerSuccessMs = 0;
  g_inFlight = 0;
}

bool postState(const pool::Snapshot& snap, bool heartbeat) {
  lynx::sync::AppLock _poolmanLock;
  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    Serial.println(F("[http] postState skipped — missing device_id/token"));
    return false;
  }

  InFlightGuard inflight;
  const String url = apiBase() + F("/api/device/state");
  const String body = buildStateJson(snap, heartbeat, deviceId);

  HTTPClient http;
  int code = 0;
  {
    lynx::sync::UnlockGuard _poolmanIo;
    if (!beginRequest(http, url)) {
      return false;
    }
    applyAuth(http, deviceId, token, true);
    Serial.printf("[http] POST state (%u bytes) heartbeat=%d\n", (unsigned)body.length(),
                  heartbeat ? 1 : 0);
    code = http.POST(body);
    if (!isSuccess(code)) {
      Serial.printf("[http] state → %d\n", code);
    }
    endRequest(http);
  }
  const bool ok = isSuccess(code);
  if (ok) {
    noteServerSuccess();
  }
  return ok;
}

bool pollCmd(CmdResult& out, uint16_t waitMs) {
  lynx::sync::AppLock _poolmanLock;
  out.hasCommand = false;
  out.commandId = "";
  out.op = "";
  out.payloadJson = "";

  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  InFlightGuard inflight;
  String url = apiBase() + F("/api/device/cmd?wait_ms=");
  url += waitMs;
  url += F("&limit=1");

  HTTPClient http;
  int code = 0;
  String payload;
  {
    lynx::sync::UnlockGuard _poolmanIo;
    if (!beginRequest(http, url)) {
      return false;
    }
    applyAuth(http, deviceId, token, false);
    code = http.GET();
    if (code == 204) {
      endRequest(http);
      noteServerSuccess();
      return true;
    }
    if (code != 200) {
      Serial.printf("[http] cmd poll → %d\n", code);
      endRequest(http);
      return false;
    }

    payload = http.getString();
    endRequest(http);
  }

  JsonDocument doc;
  if (deserializeJson(doc, payload)) {
    Serial.println(F("[http] cmd JSON parse error"));
    return false;
  }

  noteServerSuccess();
  JsonArray commands = doc["commands"].as<JsonArray>();
  if (commands.isNull() || commands.size() == 0) {
    return true;
  }
  JsonObject cmd = commands[0];
  out.hasCommand = true;
  out.commandId = cmd["id"].as<String>();
  out.op = cmd["op"].as<String>();
  serializeJson(cmd["payload"], out.payloadJson);
  Serial.printf("[http] cmd id=%s op=%s\n", out.commandId.c_str(), out.op.c_str());
  return true;
}

bool postCmdAck(const String& commandId, const char* result, const char* errorMsg) {
  lynx::sync::AppLock _poolmanLock;
  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  InFlightGuard inflight;
  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  JsonArray acks = doc["acks"].to<JsonArray>();
  JsonObject a = acks.add<JsonObject>();
  a["id"] = commandId;
  a["ts"] = nowMs();
  a["result"] = result;
  if (errorMsg) {
    a["error"] = errorMsg;
  } else {
    a["error"] = nullptr;
  }
  String body;
  serializeJson(doc, body);

  HTTPClient http;
  const String url = apiBase() + F("/api/device/cmd/ack");
  int code = 0;
  {
    lynx::sync::UnlockGuard _poolmanIo;
    if (!beginRequest(http, url)) {
      return false;
    }
    applyAuth(http, deviceId, token, true);
    code = http.POST(body);
    Serial.printf("[http] ack id=%s result=%s → %d\n", commandId.c_str(), result, code);
    endRequest(http);
  }
  const bool ok = isSuccess(code);
  if (ok) {
    noteServerSuccess();
  }
  return ok;
}

bool postLwt(const char* reason) {
  lynx::sync::AppLock _poolmanLock;
  if (!wifi::isConnected()) {
    return false;
  }
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  InFlightGuard inflight;
  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  doc["ts"] = nowMs();
  doc["online"] = false;
  doc["reason"] = reason ? reason : "shutdown";
  doc["connection_status"] = "not_connected";
  String body;
  serializeJson(doc, body);

  HTTPClient http;
  const String url = apiBase() + F("/api/device/lwt");
  int code = 0;
  {
    lynx::sync::UnlockGuard _poolmanIo;
    if (!beginRequest(http, url)) {
      return false;
    }
    applyAuth(http, deviceId, token, true);
    code = http.POST(body);
    Serial.printf("[http] lwt reason=%s → %d\n", reason ? reason : "shutdown", code);
    endRequest(http);
  }
  const bool ok = isSuccess(code);
  if (ok) {
    noteServerSuccess();
    g_lastPostedConnectionStatus = "not_connected";
  }
  return ok;
}

bool syncConnectionStatus(bool force) {
  lynx::sync::AppLock _poolmanLock;
  if (!wifi::isConnected() || !hasDeviceIdentity()) {
    return false;
  }

  const String status = wifi::connectionStatusWire();
  const uint32_t now = millis();
  if (!force && status == g_lastPostedConnectionStatus &&
      (now - g_lastConnectionStatusPostMs) < 15000) {
    return true;
  }
  // SoftAP / not_connected while STA is up still reported; skip spam when unchanged.
  if (!force && status == g_lastPostedConnectionStatus) {
    return true;
  }

  InFlightGuard inflight;
  String deviceId;
  String token;
  if (!identity(deviceId, token)) {
    return false;
  }

  JsonDocument doc;
  doc["v"] = LYNX_API_PAYLOAD_V;
  doc["device_id"] = deviceId;
  doc["connection_status"] = status;
  doc["ts"] = nowMs();
  String body;
  serializeJson(doc, body);

  HTTPClient http;
  const String url = apiBase() + F("/api/device/connection-status");
  int code = 0;
  {
    lynx::sync::UnlockGuard _poolmanIo;
    if (!beginRequest(http, url)) {
      return false;
    }
    applyAuth(http, deviceId, token, true);
    code = http.POST(body);
    endRequest(http);
  }
  const bool ok = isSuccess(code);
  if (ok) {
    noteServerSuccess();
    g_lastPostedConnectionStatus = status;
    g_lastConnectionStatusPostMs = now;
    Serial.printf("[http] connection_status → %s\n", status.c_str());
  } else {
    Serial.printf("[http] connection-status → %d\n", code);
  }
  return ok;
}

}  // namespace http_api
}  // namespace lynx
