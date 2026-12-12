#pragma once
/**
 * Per-device hardware calibration (NVS namespace separate from Wi‑Fi/identity).
 * Touch calData[5] layout matches TFT_eSPI setTouch / Touch_calibrate.ino.
 */

#include <Arduino.h>

namespace lynx {
namespace hw_cal {

/** TFT_eSPI-compatible touch calibration blob. */
struct TouchCal {
  uint16_t data[5];
  bool valid;
};

bool begin();

/** Load touch calibration; valid=false if never calibrated. */
bool loadTouch(TouchCal& out);

/** Persist touch calibration after on-device tool completes. */
bool saveTouch(const TouchCal& cal);

void clearTouch();

}  // namespace hw_cal
}  // namespace lynx
