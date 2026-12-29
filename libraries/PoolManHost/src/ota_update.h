#pragma once
/**
 * HTTPS OTA pull for Ace Host `ota_nudge` cmds.
 * Trust (v1): HTTPS + sha256 of image bytes. No GitHub token on device.
 */

#include <Arduino.h>

namespace lynx {
namespace ota {

enum class Result : uint8_t {
  OkReboot,
  Ignored,
  Error,
};

struct Outcome {
  Result result;
  const char* error;
};

Outcome handleNudge(const String& payloadJson);

/**
 * Semver-ish compare of dotted numeric versions (e.g. "0.1.2" vs "0.1.12").
 * Returns true when `remote` is strictly greater than `local`.
 */
bool isNewerVersion(const String& remote, const String& local);

}  // namespace ota
}  // namespace lynx
