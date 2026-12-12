#pragma once
/**
 * Local 2.8" ILI9341 TFT + XPT2046 resistive touch UI.
 * Pins: include/pins.h (Andrew test hardware SPI map).
 */

#include <Arduino.h>

namespace lynx {
namespace tft_ui {

bool begin();
void loop();

}  // namespace tft_ui
}  // namespace lynx
