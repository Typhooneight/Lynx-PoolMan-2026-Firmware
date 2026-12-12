#pragma once
/**
 * STA Wi‑Fi manager for PoolMan.
 * SoftAP is out of MVP — provisioning is BLE GATT (see ble_provisioner).
 */

#include <Arduino.h>

namespace lynx {
namespace wifi {

bool begin();

/** True when NVS (or secrets.h) has a non-empty STA SSID. */
bool hasStoredSsid();

bool connectFromNvs(uint32_t timeoutMs = 20000);
bool isConnected();
void loop();

/** Clear Wi‑Fi NVS after USER button hold; blink LED and restart. */
void handleResetButton();

}  // namespace wifi
}  // namespace lynx
