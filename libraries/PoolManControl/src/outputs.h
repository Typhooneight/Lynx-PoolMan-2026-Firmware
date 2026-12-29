#pragma once
/** SSR + light PWM drivers for PoolMan MVP. */

#include <Arduino.h>

namespace lynx {
namespace outputs {

bool begin();
void setMainPump(bool on);
void setSolarPump(bool on);
/** level 0..100; applied only when on=true. */
void setLight(bool on, uint8_t levelPercent);

}  // namespace outputs
}  // namespace lynx
