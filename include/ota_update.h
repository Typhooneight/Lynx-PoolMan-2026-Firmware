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

}  // namespace ota
}  // namespace lynx
