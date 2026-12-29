#include "ota_update.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <Update.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <mbedtls/sha256.h>

#include "config.h"
#include "wifi_manager.h"
#include "poolman_sync.h"

namespace lynx {
namespace ota {
namespace {

constexpr uint32_t kHttpTimeoutMs = 60000;
constexpr size_t kStreamChunk = 1024;
constexpr size_t kSha256HexLen = 64;
constexpr size_t kSha256BinLen = 32;

WiFiClientSecure g_otaTls;

void resetTls() {
  lynx::sync::AppLock _poolmanLock;
  g_otaTls.stop();
  g_otaTls.setInsecure();
}

bool looksLikeManifestUrl(const String& url) {
  lynx::sync::AppLock _poolmanLock;
  const int q = url.indexOf('?');
  String path = q >= 0 ? url.substring(0, q) : url;
  path.toLowerCase();
  return path.endsWith(F("manifest.json"));
}

bool parseSha256Hex(const String& hexIn, uint8_t out[kSha256BinLen]) {
  lynx::sync::AppLock _poolmanLock;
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
  lynx::sync::AppLock _poolmanLock;
  static const char* kHex = "0123456789abcdef";
  String out;
  out.reserve(kSha256HexLen);
  for (size_t i = 0; i < kSha256BinLen; ++i) {
    out += kHex[(digest[i] >> 4) & 0x0f];
    out += kHex[digest[i] & 0x0f];
  }
  return out;
}

bool fetchHttpsBody(const String& url, String& bodyOut, int& httpCode) {
  lynx::sync::AppLock _poolmanLock;
  lynx::sync::UnlockGuard _poolmanIo;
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
  lynx::sync::AppLock _poolmanLock;
  lynx::sync::UnlockGuard _poolmanIo;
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

}  // namespace

bool isNewerVersion(const String& remote, const String& local) {
  lynx::sync::AppLock _poolmanLock;
  auto nextPart = [](const String& s, int& idx) -> long {
    while (idx < (int)s.length() && (s.charAt(idx) == 'v' || s.charAt(idx) == 'V' ||
                                     s.charAt(idx) == ' ' || s.charAt(idx) == '.')) {
      ++idx;
    }
    if (idx >= (int)s.length()) {
      return 0;
    }
    long n = 0;
    while (idx < (int)s.length()) {
      const char c = s.charAt(idx);
      if (c < '0' || c > '9') {
        break;
      }
      n = n * 10 + (c - '0');
      ++idx;
    }
    return n;
  };

  int ri = 0;
  int li = 0;
  for (int part = 0; part < 4; ++part) {
    const long rv = nextPart(remote, ri);
    const long lv = nextPart(local, li);
    if (rv > lv) {
      return true;
    }
    if (rv < lv) {
      return false;
    }
  }
  return false;
}

Outcome handleNudge(const String& payloadJson) {
  lynx::sync::AppLock _poolmanLock;
  Outcome out{Result::Error, "bad_payload"};

  if (!wifi::isConnected()) {
    out.error = "wifi_down";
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

  if (version.length() == 0 || url.length() == 0 || sha256.length() == 0) {
    out.error = "missing_fields";
    return out;
  }

  if (version == LYNX_FIRMWARE_VERSION) {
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

  Serial.printf("[ota] nudge → version=%s url=%s\n", version.c_str(), url.c_str());
  const char* err = downloadVerifyFlash(url, expected);
  if (err) {
    out.result = Result::Error;
    out.error = err;
    return out;
  }

  out.result = Result::OkReboot;
  out.error = nullptr;
  return out;
}

}  // namespace ota
}  // namespace lynx
