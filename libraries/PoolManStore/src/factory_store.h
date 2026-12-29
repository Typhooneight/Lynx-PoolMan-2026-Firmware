#pragma once
/**
 * Durable factory identity + hardware calibration.
 *
 * Lives in dedicated flash partition `nvs_fact` (separate from runtime NVS
 * `lynx_pm` used for Wi‑Fi / tokens / last state). Survives OTA app updates and
 * Ace Host multi-part USB flash (those images do not write 0xFEC000).
 *
 * Serial is write-once once assigned at Admin pre-provisioning registration.
 * Provisioning QR payload (opaque `lynxdevices:claim:1:…`) may be updated
 * (reissue-claim / Remove Device release). Touch cal lives here too.
 */

#include <Arduino.h>

namespace lynx {
namespace factory {

/** TFT_eSPI-compatible touch calibration blob (same layout as hw_cal::TouchCal). */
struct TouchCal {
  uint16_t data[5];
  bool valid;
};

bool begin();

bool getSerial(String& out);
/** Write serial only when empty. Returns false if locked or invalid. */
bool setSerialIfEmpty(const String& serial);
bool hasSerial();

/**
 * Provisioning QR text stored in factory NVS.
 * Preferred: opaque `lynxdevices:claim:1:<device_id>:<claim_secret>`.
 * Legacy https claim URLs still accepted for transition.
 */
bool getQrPayload(String& out);
bool setQrPayload(const String& qrPayload);

/** @deprecated Prefer getQrPayload / setQrPayload (aliases). */
bool getQrUrl(String& out);
bool setQrUrl(const String& qrUrl);

/**
 * Read API for TFT / UI: the provisioning claim payload to encode in a QR.
 * Returns false if unset.
 */
bool getProvisioningQr(String& out);
bool hasProvisioningQr();

/** Bundled identity snapshot for splash / provisioning UI. */
struct ProvisioningPayload {
  String serial;
  String qrPayload;  // encode this in the on-device / printed QR
  String deviceId;
  bool hasQr;
};

/** Fills serial/device_id when present; returns true only when qrPayload is non-empty. */
bool loadProvisioningPayload(ProvisioningPayload& out);

bool getDeviceId(String& out);
/** Write device_id only when empty. */
bool setDeviceIdIfEmpty(const String& deviceId);

bool loadTouch(TouchCal& out);
bool saveTouch(const TouchCal& cal);
void clearTouch();

/**
 * One-shot migrate serial from runtime NVS (`lynx_pm`) and touch from
 * legacy `lynx_hw` namespace into `nvs_fact`. Safe to call every boot.
 */
void migrateFromLegacyIfNeeded();

}  // namespace factory
}  // namespace lynx
