#pragma once
/**
 * Thin TFT-facing accessor for the durable provisioning claim QR.
 *
 * Source of truth: include/factory_store.h (PP-17)
 *   lynx::factory::getProvisioningQr(String&)
 *   lynx::factory::hasProvisioningQr()
 *   lynx::factory::loadProvisioningPayload(ProvisioningPayload&)  // encode qrUrl
 *
 * SoftAP is for Wi‑Fi setup; claim QR remains BLE / Lynx Devices scan.
 */

#include <Arduino.h>

namespace lynx {
namespace claim_qr {

/** Load claim QR URL for encoding on the TFT overlay. */
bool getUrl(String& out);

/** True when factory store has a non-empty provisioning QR. */
bool hasUrl();

}  // namespace claim_qr
}  // namespace lynx
