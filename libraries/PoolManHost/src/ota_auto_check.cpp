#include "ota_auto_check.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

#include "config.h"
#include "nvs_store.h"
#include "wifi_manager.h"
#include "poolman_sync.h"

namespace lynx {
namespace ota_auto {
namespace {

constexpr uint32_t kHttpTimeoutMs = 20000;

WiFiClientSecure g_autoTls;
uint32_t g_nextCheckAtMs = 0;
bool g_started = false;
bool g_bootDelayScheduled = false;

void resetTls() {
  lynx::sync::AppLock _poolmanLock;
  g_autoTls.stop();
  g_autoTls.setInsecure();
}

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

bool deviceIdentity(String& deviceId, String& token) {
  lynx::sync::AppLock _poolmanLock;
  if (!nvs::getDeviceId(deviceId) || deviceId.length() == 0) {
    return false;
  }
  if (!nvs::getDeviceToken(token) || token.length() == 0) {
    return false;
  }
  return true;
}

void scheduleNext(uint32_t delayMs) {
  lynx::sync::AppLock _poolmanLock;
  g_nextCheckAtMs = millis() + delayMs;
}

String latestManifestUrl(const String& firmwareRepo) {
  lynx::sync::AppLock _poolmanLock;
  String owner = LYNX_FIRMWARE_GITHUB_OWNER;
  String repo = LYNX_FIRMWARE_GITHUB_REPO;
  if (firmwareRepo.length() > 0) {
    const int slash = firmwareRepo.indexOf('/');
    if (slash > 0 && slash < (int)firmwareRepo.length() - 1) {
      owner = firmwareRepo.substring(0, slash);
      repo = firmwareRepo.substring(slash + 1);
    }
  }
  String url = F("https://github.com/");
  url += owner;
  url += F("/");
  url += repo;
  url += F("/releases/latest/download/manifest.json");
  return url;
}

bool fetchHttpsBody(const String& url, String& bodyOut, int& httpCode, bool authAceHost) {
  lynx::sync::AppLock _poolmanLock;
  lynx::sync::UnlockGuard _poolmanIo;
  bodyOut = "";
  httpCode = 0;
  resetTls();

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setRedirectLimit(8);

  if (!http.begin(g_autoTls, url)) {
    Serial.printf("[ota-auto] begin failed url=%s\n", url.c_str());
    return false;
  }

  http.addHeader(F("User-Agent"), F("Lynx-PoolMan-2026-Firmware"));
  http.addHeader(F("Accept"), F("application/json, */*"));
  http.addHeader(F("Connection"), F("close"));

  if (authAceHost) {
    String deviceId;
    String token;
    if (!deviceIdentity(deviceId, token)) {
      http.end();
      g_autoTls.stop();
      return false;
    }
    http.addHeader(F("Authorization"), String(F("Bearer ")) + token);
    http.addHeader(F("X-Device-Id"), deviceId);
    http.addHeader(F("X-Device-Token"), token);
  }

  httpCode = http.GET();
  if (httpCode != 200) {
    Serial.printf("[ota-auto] GET %s → %d\n", url.c_str(), httpCode);
    http.end();
    g_autoTls.stop();
    return false;
  }
  bodyOut = http.getString();
  http.end();
  g_autoTls.stop();
  return true;
}

bool parseManifestFields(const String& body, String& version, String& binUrl, String& sha256,
                         String& minHw) {
  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    Serial.println(F("[ota-auto] JSON parse error"));
    return false;
  }
  version = doc["version"].isNull() ? "" : doc["version"].as<String>();
  binUrl = doc["url"].isNull() ? "" : doc["url"].as<String>();
  sha256 = doc["sha256"].isNull() ? "" : doc["sha256"].as<String>();
  minHw = doc["min_hw"].isNull() ? "" : doc["min_hw"].as<String>();
  return version.length() > 0 && binUrl.length() > 0 && sha256.length() > 0;
}

String buildNudgePayload(const String& version, const String& url, const String& sha256,
                         const String& minHw) {
  JsonDocument doc;
  doc["version"] = version;
  doc["url"] = url;
  doc["sha256"] = sha256;
  if (minHw.length() > 0) {
    doc["min_hw"] = minHw;
  }
  String out;
  serializeJson(doc, out);
  return out;
}

enum class Policy : uint8_t { Unavailable, Hold, Force, Auto };

Policy fetchAceHostPolicy(String& version, String& binUrl, String& sha256, String& minHw,
                          String& firmwareRepo, uint32_t& checkAfterMs) {
  version = "";
  binUrl = "";
  sha256 = "";
  minHw = "";
  firmwareRepo = "";
  checkAfterMs = 0;

  String deviceId;
  String token;
  if (!deviceIdentity(deviceId, token)) {
    return Policy::Unavailable;
  }

  const String url = apiBase() + F("/api/device/ota/check");
  String body;
  int code = 0;
  Serial.printf("[ota-auto] Ace Host policy %s\n", url.c_str());
  if (!fetchHttpsBody(url, body, code, true)) {
    if (code == 404 || code == 501 || code == 405) {
      Serial.println(F("[ota-auto] Ace Host ota/check not available — GitHub fallback"));
      return Policy::Unavailable;
    }
    Serial.println(F("[ota-auto] Ace Host policy fetch failed — GitHub fallback"));
    return Policy::Unavailable;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    Serial.println(F("[ota-auto] Ace Host policy JSON parse error"));
    return Policy::Unavailable;
  }

  if (!doc["check_after_s"].isNull()) {
    const long s = doc["check_after_s"].as<long>();
    if (s > 0 && s < 86400L * 7) {
      checkAfterMs = (uint32_t)s * 1000UL;
    }
  }

  if (!doc["firmware_repo"].isNull()) {
    firmwareRepo = doc["firmware_repo"].as<String>();
  }

  const bool holdFlag = !doc["hold"].isNull() && doc["hold"].as<bool>();
  String policyStr = doc["policy"].isNull() ? "" : doc["policy"].as<String>();
  policyStr.toLowerCase();

  if (holdFlag || policyStr == F("hold")) {
    return Policy::Hold;
  }

  JsonVariantConst target = doc["target"];
  if (!target.isNull() && target.is<JsonObjectConst>()) {
    JsonObjectConst t = target.as<JsonObjectConst>();
    version = t["version"].isNull() ? "" : t["version"].as<String>();
    binUrl = t["url"].isNull() ? "" : t["url"].as<String>();
    sha256 = t["sha256"].isNull() ? "" : t["sha256"].as<String>();
    minHw = t["min_hw"].isNull() ? "" : t["min_hw"].as<String>();
  }

  if (policyStr == F("force") || policyStr == F("pin")) {
    return Policy::Force;
  }
  return Policy::Auto;
}

bool fetchGithubLatest(const String& firmwareRepo, String& version, String& binUrl, String& sha256,
                       String& minHw) {
  const String url = latestManifestUrl(firmwareRepo);
  String body;
  int code = 0;
  Serial.printf("[ota-auto] GitHub latest manifest %s\n", url.c_str());
  if (!fetchHttpsBody(url, body, code, false)) {
    return false;
  }
  return parseManifestFields(body, version, binUrl, sha256, minHw);
}

ota::Outcome applyTarget(const String& version, const String& binUrl, const String& sha256,
                         const String& minHw, bool requireNewer) {
  if (version.length() == 0 || binUrl.length() == 0 || sha256.length() == 0) {
    return {ota::Result::Ignored, "no_target"};
  }

  if (version == LYNX_FIRMWARE_VERSION) {
    Serial.printf("[ota-auto] already on %s\n", LYNX_FIRMWARE_VERSION);
    return {ota::Result::Ignored, "already_current"};
  }

  if (requireNewer && !ota::isNewerVersion(version, LYNX_FIRMWARE_VERSION)) {
    Serial.printf("[ota-auto] remote %s not newer than %s — skip\n", version.c_str(),
                  LYNX_FIRMWARE_VERSION);
    return {ota::Result::Ignored, "not_newer"};
  }

  Serial.printf("[ota-auto] applying version=%s\n", version.c_str());
  return ota::handleNudge(buildNudgePayload(version, binUrl, sha256, minHw));
}

ota::Outcome runCheck() {
  lynx::sync::AppLock _poolmanLock;
  if (wifi::softApActive() || !wifi::isConnected()) {
    return {ota::Result::Ignored, "offline_or_softap"};
  }

  String version;
  String binUrl;
  String sha256;
  String minHw;
  String firmwareRepo;
  uint32_t checkAfterMs = 0;

  const Policy policy =
      fetchAceHostPolicy(version, binUrl, sha256, minHw, firmwareRepo, checkAfterMs);
  if (checkAfterMs > 0) {
    scheduleNext(checkAfterMs);
  }

  if (policy == Policy::Hold) {
    Serial.println(F("[ota-auto] Ace Host hold — skip"));
    if (checkAfterMs == 0) {
      scheduleNext(LYNX_OTA_AUTO_INTERVAL_MS);
    }
    return {ota::Result::Ignored, "hold"};
  }

  if (policy == Policy::Force) {
    if (version.length() == 0 || binUrl.length() == 0 || sha256.length() == 0) {
      Serial.println(F("[ota-auto] force/pin missing target fields"));
      scheduleNext(LYNX_OTA_AUTO_RETRY_MS);
      return {ota::Result::Error, "force_incomplete"};
    }
    const ota::Outcome out = applyTarget(version, binUrl, sha256, minHw, /*requireNewer=*/false);
    if (out.result == ota::Result::Error) {
      scheduleNext(LYNX_OTA_AUTO_RETRY_MS);
    } else if (out.result == ota::Result::Ignored && checkAfterMs == 0) {
      scheduleNext(LYNX_OTA_AUTO_INTERVAL_MS);
    }
    return out;
  }

  if (version.length() == 0 || binUrl.length() == 0 || sha256.length() == 0) {
    if (!fetchGithubLatest(firmwareRepo, version, binUrl, sha256, minHw)) {
      scheduleNext(LYNX_OTA_AUTO_RETRY_MS);
      return {ota::Result::Error, "github_fetch"};
    }
  }

  const ota::Outcome out = applyTarget(version, binUrl, sha256, minHw, /*requireNewer=*/true);
  if (out.result == ota::Result::Error) {
    scheduleNext(LYNX_OTA_AUTO_RETRY_MS);
  } else if (out.result == ota::Result::Ignored && checkAfterMs == 0) {
    scheduleNext(LYNX_OTA_AUTO_INTERVAL_MS);
  }
  return out;
}

}  // namespace

void begin() {
  lynx::sync::AppLock _poolmanLock;
  g_started = true;
  g_bootDelayScheduled = false;
  g_nextCheckAtMs = 0;
  Serial.printf("[ota-auto] enabled repo=%s/%s first_ms=%u interval_ms=%u\n",
                LYNX_FIRMWARE_GITHUB_OWNER, LYNX_FIRMWARE_GITHUB_REPO,
                (unsigned)LYNX_OTA_AUTO_FIRST_MS, (unsigned)LYNX_OTA_AUTO_INTERVAL_MS);
}

ota::Outcome loopTick() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_started) {
    return {ota::Result::Ignored, "not_started"};
  }

  if (wifi::softApActive() || !wifi::isConnected()) {
    g_bootDelayScheduled = false;
    g_nextCheckAtMs = 0;
    return {ota::Result::Ignored, "offline_or_softap"};
  }

  const uint32_t now = millis();
  if (!g_bootDelayScheduled) {
    g_bootDelayScheduled = true;
    scheduleNext(LYNX_OTA_AUTO_FIRST_MS);
    Serial.printf("[ota-auto] first check in %u ms\n", (unsigned)LYNX_OTA_AUTO_FIRST_MS);
    return {ota::Result::Ignored, "boot_delay"};
  }

  if ((int32_t)(now - g_nextCheckAtMs) < 0) {
    return {ota::Result::Ignored, "rate_limit"};
  }

  scheduleNext(LYNX_OTA_AUTO_INTERVAL_MS);
  return runCheck();
}

}  // namespace ota_auto
}  // namespace lynx