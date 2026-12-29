#pragma once
/**
 * Factory line protocol for Admin pre-provisioning → factory store.
 *
 * With ARDUINO_USB_CDC_ON_BOOT=1, `Serial` is native USB CDC and Admin flash
 * uses the CP210x bridge on UART0 (`Serial0`). This console listens on BOTH
 * so FACTORY_SET after Web Serial flash reaches the device.
 *
 * Lines (UTF-8, '\\n' terminated; '\\r' ignored):
 *   FACTORY_GET
 *   FACTORY_SET {"serial":"PMAN-XXXX","qr_payload":"lynxdevices:claim:…","device_id":"uuid"}
 *
 * Replies:
 *   FACTORY {"serial":"…","qr_payload":"…","device_id":"…","has_cal":true|false,"fw":"…"}
 *   FACTORY_OK {…same snapshot…}
 *   FACTORY_ERR <reason>
 *
 * SoftAP button on RXD0 is deferred after boot so UART0 RX stays free for this
 * window (see wifi_manager). BLE factory char remains the wireless alternative.
 */

#include <Arduino.h>

namespace lynx {
namespace factory_console {

void begin();
/** Call from loop() — non-blocking line reader on USB CDC and/or UART0. */
void loop();

}  // namespace factory_console
}  // namespace lynx
