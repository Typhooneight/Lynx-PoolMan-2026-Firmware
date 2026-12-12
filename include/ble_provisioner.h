#pragma once
/**
 * BLE GATT provisioner — replaces SoftAP for PoolMan MVP.
 * See ble_gatt_uuids.h for UUIDs and JSON contracts (iOS mirrors).
 */

#include <Arduino.h>

namespace lynx {
namespace ble {

bool begin();
void loop();

/** True after a successful provision write that stored Wi‑Fi (+ optional token). */
bool provisionReceived();

/** Advertised GAP name currently in use (Lynx-XXXX). */
String advertisedName();

}  // namespace ble
}  // namespace lynx
