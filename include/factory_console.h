#pragma once
/**
 * USB CDC line protocol for Admin pre-provisioning → factory store.
 *
 * Lines (UTF-8, '\\n' terminated; '\\r' ignored):
 *   FACTORY_GET
 *   FACTORY_SET {"serial":"PMAN-XXXX","qr_url":"https://…/claim?…","device_id":"uuid"}
 *
 * Replies:
 *   FACTORY {"serial":"…","qr_url":"…","device_id":"…","has_cal":true|false,"fw":"…"}
 *   FACTORY_OK {…same snapshot…}
 *   FACTORY_ERR <reason>
 *
 * Factory identity write uses USB or BLE — not SoftAP. SoftAP is for Wi‑Fi
 * setup only. Prefer USB after Admin Web Serial flash; BLE factory char is
 * the wireless alternative (see ble_gatt_uuids.h).
 */

#include <Arduino.h>

namespace lynx {
namespace factory_console {

void begin();
/** Call from loop() — non-blocking line reader on Serial (USB CDC). */
void loop();

}  // namespace factory_console
}  // namespace lynx
