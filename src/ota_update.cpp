#include "ota_update.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>

#include "ble_provisioner.h"
#include "config.h"
#include "wifi_manager.h"

namespace lynx {
namespace ota {
namespace {

constexpr uint32_t kHttpTimeoutMs = 60000;
constexpr size_t kStreamChunk = 1024;
constexpr size_t kSha256HexLen = 64;
constexpr size_t kSha256BinLen = 32;

WiFiClientSecure g_otaTls;

uint32_t g_lastAutoAttemptMs = 0;
bool g_autoBootDelayDone = false;
bool g_busy = false;
const char* g_status = "idle";

void resetTls() {
  g_otaTls.stop();
  g_otaTls.setInsecure();
}

bool looksLikeManifestUrl(const String& url) {
  const int q = url.indexOf('?');
  String path = q >= 0 ? url.substring(0, q) : url;
  path.toLowerCase();
  return path.endsWith(F("manifest.json"));
}

bool parseSha256Hex(const String& hexIn, uint8_t out[kSha256BinLen]) {
  String hex = hexIn;
  hex.trim();
  hex.toLowerCase();
  if (hex.startsWith(F("0x"))) {
    hex.remove(0, 2);
  }
  if (hex.length() != kSha256HexLen) {
    return false;
  }
  auto nibble = [](char c) -> int {
    if (c >= '0' && c <= '9') {
      return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
      return 10 + (c - 'a');
    }
    return -1;
  };
  for (size_t i = 0; i < kSha256BinLen; ++i) {
    const int hi = nibble(hex.charAt((int)(i * 2)));
    const int lo = nibble(hex.charAt((int)(i * 2 + 1)));
    if (hi < 0 || lo < 0) {
      return false;
    }
    out[i] = (uint8_t)((hi << 4) | lo);
  }
  return true;
}

String sha256ToHex(const uint8_t digest[kSha256BinLen]) {
  static const char* kHex = "0123456789abcdef";
  String out;
  out.reserve(kSha256HexLen);
  for (size_t i = 0; i < kSha256BinLen; ++i) {
    out += kHex[(digest[i] >> 4) & 0x0f];
    out += kHex[digest[i] & 0x0f];
  }
  return out;
}

/** Strip leading 'v' and any -/+ suffix; parse up to 3 numeric parts. */
bool parseSemverParts(const String& in, int parts[3]) {
  parts[0] = parts[1] = parts[2] = 0;
  String s = in;
  s.trim();
  if (s.length() == 0) {
    return false;
  }
  if (s.charAt(0) == 'v' || s.charAt(0) == 'V') {
    s.remove(0, 1);
  }
  const int dash = s.indexOf('-');
  if (dash >= 0) {
    s = s.substring(0, dash);
  }
  const int plus = s.indexOf('+');
  if (plus >= 0) {
    s = s.substring(0, plus);
  }
  if (s.length() == 0) {
    return false;
  }

  int idx = 0;
  int value = 0;
  bool inNum = false;
  for (size_t i = 0; i < (size_t)s.length() && idx < 3; ++i) {
    const char c = s.charAt((int)i);
    if (c >= '0' && c <= '9') {
      value = value * 10 + (c - '0');
      inNum = true;
    } else if (c == '.' && inNum) {
      parts[idx++] = value;
      value = 0;
      inNum = false;
    } else {
      return false;
    }
  }
  if (inNum && idx < 3) {
    parts[idx++] = value;
  }
  return idx > 0;
}

/**
 * Compare semver-ish strings. Returns <0 if a<b, 0 if equal core, >0 if a>b.
 * Pre-release suffixes are ignored for ordering (treated as core equal).
 */
int compareVersions(const String& a, const String& b) {
  int pa[3], pb[3];
  if (!parseSemverParts(a, pa) || !parseSemverParts(b, pb)) {
    // Fall back to string compare after normalizing 'v'.
    String na = a;
    String nb = b;
    na.trim();
    nb.trim();
    if (na.startsWith("v") || na.startsWith("V")) {
      na.remove(0, 1);
    }
    if (nb.startsWith("v") || nb.startsWith("V")) {
      nb.remove(0, 1);
    }
    return na.compareTo(nb);
  }
  for (int i = 0; i < 3; ++i) {
    if (pa[i] < pb[i]) {
      return -1;
    }
    if (pa[i] > pb[i]) {
      return 1;
    }
  }
  return 0;
}

String latestManifestUrl() {
  String url = F("https://github.com/");
  url += LYNX_FIRMWARE_GITHUB_OWNER;
  url += '/';
  url += LYNX_FIRMWARE_GITHUB_REPO;
  url += F("/releases/latest/download/manifest.json");
  return url;
}

bool fetchHttpsBody(const String& url, String& bodyOut, int& httpCode) {
  bodyOut = "";
  httpCode = 0;
  resetTls();

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setRedirectLimit(5);

  if (!http.begin(g_otaTls, url)) {
    return false;
  }
  http.addHeader(F("User-Agent"), F("Lynx-PoolMan-2026-Firmware"));
  http.addHeader(F("Accept"), F("*/*"));
  http.addHeader(F("Connection"), F("close"));

  httpCode = http.GET();
  if (httpCode != 200) {
    http.end();
    g_otaTls.stop();
    return false;
  }
  bodyOut = http.getString();
  http.end();
  g_otaTls.stop();
  return true;
}

bool fetchManifest(const String& manifestUrl, String& version, String& binUrl, String& sha256,
                   String& minHw) {
  String body;
  int code = 0;
  if (!fetchHttpsBody(manifestUrl, body, code)) {
    return false;
  }
  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    return false;
  }
  if (!doc["version"].isNull()) {
    version = doc["version"].as<String>();
  }
  if (!doc["url"].isNull()) {
    binUrl = doc["url"].as<String>();
  }
  if (!doc["sha256"].isNull()) {
    sha256 = doc["sha256"].as<String>();
  }
  if (!doc["min_hw"].isNull()) {
    minHw = doc["min_hw"].as<String>();
  }
  return binUrl.length() > 0 && sha256.length() > 0 && version.length() > 0;
}

const char* downloadVerifyFlash(const String& binUrl, const uint8_t expected[kSha256BinLen]) {
  resetTls();

  HTTPClient http;
  http.setTimeout(kHttpTimeoutMs);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_FORCE_FOLLOW_REDIRECTS);
  http.setRedirectLimit(8);

  if (!http.begin(g_otaTls, binUrl)) {
    return "begin_failed";
  }
  http.addHeader(F("User-Agent"), F("Lynx-PoolMan-2026-Firmware"));
  http.addHeader(F("Accept"), F("application/octet-stream"));
  http.addHeader(F("Connection"), F("close"));

  const int code = http.GET();
  if (code != 200) {
    Serial.printf("[ota] bin GET → %d\n", code);
    http.end();
    g_otaTls.stop();
    return "http_error";
  }

  const int contentLength = http.getSize();
  WiFiClient& stream = http.getStream();
  const size_t freeSpace = UPDATE_SIZE_UNKNOWN;
  size_t updateSize = UPDATE_SIZE_UNKNOWN;
  bool knownLength = false;
  if (contentLength > 0) {
    updateSize = (size_t)contentLength;
    knownLength = true;
  }

  Serial.printf("[ota] downloading len=%d\n", contentLength);

  if (!Update.begin(updateSize)) {
    Serial.printf("[ota] Update.begin failed err=%u\n", (unsigned)Update.getError());
    http.end();
    g_otaTls.stop();
    return "flash_begin";
  }

  mbedtls_sha256_context shaCtx;
  mbedtls_sha256_init(&shaCtx);
  mbedtls_sha256_starts(&shaCtx, 0);

  uint8_t buf[kStreamChunk];
  size_t written = 0;
  const uint32_t started = millis();

  while (true) {
    if (knownLength && written >= updateSize) {
      break;
    }
    size_t avail = stream.available();
    if (avail == 0) {
      if (millis() - started > kHttpTimeoutMs) {
        Update.abort();
        http.end();
        g_otaTls.stop();
        mbedtls_sha256_free(&shaCtx);
        return written == 0 ? "timeout" : "timeout_partial";
      }
      if (!knownLength && !http.connected() && !stream.available()) {
        break;
      }
      delay(1);
      yield();
      continue;
    }

    const size_t need = knownLength ? (updateSize - written) : kStreamChunk;
    const size_t toRead = avail > kStreamChunk ? kStreamChunk : avail;
    const size_t nWant = toRead > need ? need : toRead;
    const int n = stream.readBytes(buf, nWant);
    if (n <= 0) {
      delay(1);
      yield();
      continue;
    }

    mbedtls_sha256_update(&shaCtx, buf, (size_t)n);
    const size_t w = Update.write(buf, (size_t)n);
    if (w != (size_t)n) {
      Update.abort();
      http.end();
      g_otaTls.stop();
      mbedtls_sha256_free(&shaCtx);
      return "flash_write";
    }
    written += (size_t)n;
    yield();
  }

  http.end();
  g_otaTls.stop();

  if (written == 0) {
    Update.abort();
    mbedtls_sha256_free(&shaCtx);
    return "empty_image";
  }
  if (knownLength && written != updateSize) {
    Update.abort();
    mbedtls_sha256_free(&shaCtx);
    return "size_mismatch";
  }

  uint8_t digest[kSha256BinLen];
  mbedtls_sha256_finish(&shaCtx, digest);
  mbedtls_sha256_free(&shaCtx);

  if (memcmp(digest, expected, kSha256BinLen) != 0) {
    Serial.printf("[ota] sha256 mismatch got=%s\n", sha256ToHex(digest).c_str());
    Update.abort();
    return "sha256_mismatch";
  }

  if (!Update.end(true)) {
    Serial.printf("[ota] Update.end failed err=%u\n", (unsigned)Update.getError());
    return "flash_end";
  }

  (void)freeSpace;
  Serial.printf("[ota] verified sha256 ok, wrote %u bytes\n", (unsigned)written);
  return nullptr;
}

Outcome applyTarget(const String& version, const String& url, const String& sha256,
                    const String& minHw, bool allowDowngradeOrEqual) {
  Outcome out{Result::Error, "bad_payload"};

  if (version.length() == 0 || url.length() == 0 || sha256.length() == 0) {
    out.error = "missing_fields";
    return out;
  }

  const int cmp = compareVersions(version, LYNX_FIRMWARE_VERSION);
  if (!allowDowngradeOrEqual && cmp <= 0) {
    out.result = Result::Ignored;
    out.error = (cmp == 0) ? "already_current" : "remote_older";
    return out;
  }
  if (allowDowngradeOrEqual && version == LYNX_FIRMWARE_VERSION) {
    out.result = Result::Ignored;
    out.error = "already_current";
    return out;
  }

  if (minHw.length() > 0 && minHw != LYNX_HW_REVISION) {
    out.result = Result::Ignored;
    out.error = "hw_mismatch";
    return out;
  }

  uint8_t expected[kSha256BinLen];
  if (!parseSha256Hex(sha256, expected)) {
    out.error = "bad_sha256";
    return out;
  }

  g_status = "updating";
  Serial.printf("[ota] → version=%s url=%s\n", version.c_str(), url.c_str());
  const char* err = downloadVerifyFlash(url, expected);
  if (err) {
    out.result = Result::Error;
    out.error = err;
    g_status = "error";
    return out;
  }

  out.result = Result::OkReboot;
  out.error = nullptr;
  return out;
}

bool autoCheckAllowed() {
  if (g_busy) {
    return false;
  }
  if (wifi::softApActive()) {
    g_status = "idle";
    return false;
  }
  if (!wifi::isConnected()) {
    g_status = "idle";
    return false;
  }
  if (ble::isJoining()) {
    g_status = "idle";
    return false;
  }
  return true;
}

}  // namespace

Outcome handleNudge(const String& payloadJson) {
  Outcome out{Result::Error, "bad_payload"};

  if (!wifi::isConnected()) {
    out.error = "wifi_down";
    return out;
  }
  if (wifi::softApActive()) {
    out.error = "softap_active";
    return out;
  }

  JsonDocument doc;
  if (payloadJson.length() == 0 || deserializeJson(doc, payloadJson)) {
    return out;
  }

  String version = doc["version"].isNull() ? "" : doc["version"].as<String>();
  String url = doc["url"].isNull() ? "" : doc["url"].as<String>();
  String sha256 = doc["sha256"].isNull() ? "" : doc["sha256"].as<String>();
  String minHw = doc["min_hw"].isNull() ? "" : doc["min_hw"].as<String>();

  if (url.length() > 0 && looksLikeManifestUrl(url)) {
    String mVersion, mUrl, mSha, mHw;
    if (!fetchManifest(url, mVersion, mUrl, mSha, mHw)) {
      out.error = "manifest_fetch";
      return out;
    }
    if (version.length() == 0) {
      version = mVersion;
    }
    if (sha256.length() == 0) {
      sha256 = mSha;
    }
    if (minHw.length() == 0) {
      minHw = mHw;
    }
    url = mUrl;
  }

  g_busy = true;
  // Admin force-target may pin any version (including same/older rebuilds by URL).
  out = applyTarget(version, url, sha256, minHw, /*allowDowngradeOrEqual=*/true);
  g_busy = false;
  if (out.result == Result::Ignored && out.error && strcmp(out.error, "already_current") == 0) {
    g_status = "current";
  } else if (out.result == Result::Error) {
    g_status = "error";
  }
  return out;
}

Outcome loopAutoCheck() {
  Outcome out{Result::Ignored, "skipped"};

  if (!LYNX_OTA_AUTO_ENABLED) {
    return out;
  }

  const uint32_t now = millis();
  if (!g_autoBootDelayDone) {
    if (now < LYNX_OTA_AUTO_BOOT_DELAY_MS) {
      g_status = "waiting";
      return out;
    }
    g_autoBootDelayDone = true;
  }

  if (g_lastAutoAttemptMs != 0 && (now - g_lastAutoAttemptMs) < LYNX_OTA_AUTO_INTERVAL_MS) {
    return out;
  }

  if (!autoCheckAllowed()) {
    // Do not burn the interval while SoftAP / offline / BLE join — retry soon.
    return out;
  }

  g_lastAutoAttemptMs = now;
  g_busy = true;
  g_status = "checking";

  const String manifestUrl = latestManifestUrl();
  Serial.printf("[ota] auto-check %s\n", manifestUrl.c_str());

  String version, binUrl, sha256, minHw;
  int code = 0;
  String body;
  if (!fetchHttpsBody(manifestUrl, body, code)) {
    Serial.printf("[ota] auto manifest GET → %d\n", code);
    out.result = Result::Error;
    out.error = (code == 404) ? "manifest_404" : "manifest_fetch";
    g_status = "error";
    g_busy = false;
    return out;
  }

  JsonDocument doc;
  if (deserializeJson(doc, body)) {
    out.result = Result::Error;
    out.error = "manifest_parse";
    g_status = "error";
    g_busy = false;
    return out;
  }
  if (!doc["version"].isNull()) {
    version = doc["version"].as<String>();
  }
  if (!doc["url"].isNull()) {
    binUrl = doc["url"].as<String>();
  }
  if (!doc["sha256"].isNull()) {
    sha256 = doc["sha256"].as<String>();
  }
  if (!doc["min_hw"].isNull()) {
    minHw = doc["min_hw"].as<String>();
  }

  // Auto path never downgrades — only flash when remote is strictly newer.
  out = applyTarget(version, binUrl, sha256, minHw, /*allowDowngradeOrEqual=*/false);
  g_busy = false;

  if (out.result == Result::Ignored) {
    g_status = "current";
    Serial.printf("[ota] auto: %s (local=%s remote=%s)\n", out.error ? out.error : "ignored",
                  LYNX_FIRMWARE_VERSION, version.c_str());
  } else if (out.result == Result::Error) {
    g_status = "error";
    Serial.printf("[ota] auto failed: %s\n", out.error ? out.error : "?");
  } else {
    Serial.println(F("[ota] auto update staged — reboot"));
  }
  return out;
}

const char* statusLabel() {
  return g_status ? g_status : "idle";
}

}  // namespace ota
}  // namespace lynx
