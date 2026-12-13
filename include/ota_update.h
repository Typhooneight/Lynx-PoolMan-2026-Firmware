#pragma once
/**
 * HTTPS OTA for Ace Host `ota_nudge` and device-side GitHub Releases auto-check.
 *
 * Trust (v1): HTTPS + sha256 of image bytes. No GitHub token on device.
 * Auto-check polls this product's public Releases `manifest.json`, compares
 * versions, and flashes when newer. SoftAP / offline / BLE-joining skip.
 * Admin `ota_nudge` remains the force/pin path.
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

/** Apply an `ota_nudge` payload JSON object (does not ack or reboot). */
Outcome handleNudge(const String& payloadJson);

/**
 * Periodic GitHub Releases auto-check. Call from main loop when STA may be up.
 * Rate-limited; skips SoftAP, offline, and BLE Wi‑Fi join. On OkReboot the
 * caller should post LWT then ESP.restart().
 */
Outcome loopAutoCheck();

/** Short UI/status token: idle | waiting | checking | updating | current | error */
const char* statusLabel();

}  // namespace ota
}  // namespace lynx
