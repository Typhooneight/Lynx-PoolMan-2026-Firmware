#pragma once
/**
 * Thin TFT-facing accessor for the durable provisioning claim QR.
 *
 * Source of truth: include/factory_store.h
 *   lynx::factory::getProvisioningQr(String&)
 *   lynx::factory::hasProvisioningQr()
 *   lynx::factory::loadProvisioningPayload(ProvisioningPayload&)  // encode qrPayload
 *
 * Preferred payload: opaque `lynxdevices:claim:1:<device_id>:<claim_secret>`.
 * SoftAP is for Wi‑Fi setup; claim QR remains BLE / Lynx Devices scan.
 */

#include <Arduino.h>

namespace lynx {
namespace claim_qr {

/** Load claim QR payload text for encoding on the TFT overlay. */
bool getUrl(String& out);

/** True when factory store has a non-empty provisioning QR. */
bool hasUrl();

}  // namespace claim_qr
}  // namespace lynx
