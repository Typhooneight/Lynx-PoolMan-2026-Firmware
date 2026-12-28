#pragma once
/**
 * Local 2.8" ILI9341 TFT + XPT2046 resistive touch UI.
 * Pins: include/pins.h (Andrew test hardware SPI map).
 *
 * Boot: 4s splash (pool scene + logo). Tap during splash runs touch
 * calibration (TFT_eSPI-compatible calData[5]) stored in factory nvs_fact.
 *
 * Main UI: small bottom-right button opens a full-screen claim QR overlay
 * (lynx::factory::getProvisioningQr). Any subsequent touch returns to the
 * main page. Provisioning: BLE + Lynx Devices QR; SoftAP portal when Wi‑Fi unset.
 */

#include <Arduino.h>

namespace lynx {
namespace tft_ui {

/** Drive TFT_BL (GPIO13) solid HIGH/LOW. Safe to call before begin(). */
void setBacklight(bool on);

bool begin();
void loop();

/** Redraw claim QR overlay when open (after FACTORY_SET updates factory NVS). */
void refreshClaimQrOverlayIfOpen();

}  // namespace tft_ui
}  // namespace lynx
