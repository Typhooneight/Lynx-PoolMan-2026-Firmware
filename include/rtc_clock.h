#pragma once
/**
 * DS3231 RTC helper for local TFT clock (I2C SDA/SCL from pins.h).
 * Soft-fails if the chip is absent — UI shows "--:--" instead.
 */

#include <Arduino.h>

namespace lynx {
namespace rtc_clock {

bool begin();
/** True when a DS3231 responded on the bus. */
bool available();
/** Fill HH:MM (24h). Returns false if RTC unavailable. */
bool formatHm(char* out, size_t outLen);

}  // namespace rtc_clock
}  // namespace lynx
