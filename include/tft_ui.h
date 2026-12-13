#pragma once
/**
 * Local 2.8" ILI9341 TFT + XPT2046 resistive touch UI.
 * Pins: include/pins.h (Andrew test hardware SPI map).
 *
 * Boot: 4s splash (pool scene + logo). Tap during splash runs touch
 * calibration (TFT_eSPI-compatible calData[5]) stored in factory nvs_fact.
 */

#include <Arduino.h>

namespace lynx {
namespace tft_ui {

/** Drive TFT_BL (GPIO13) solid HIGH/LOW. Safe to call before begin(). */
void setBacklight(bool on);

bool begin();
void loop();

}  // namespace tft_ui
}  // namespace lynx
