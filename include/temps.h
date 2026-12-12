#pragma once
/**
 * Read-only temperature inputs:
 *   OneWire pool (GPIO41), OneWire solar return (GPIO42),
 *   roof NTC ADC (GPIO4), DHT21 ambient (GPIO5).
 * Missing sensors report invalid; Auto logic skips them.
 */

#include <Arduino.h>

namespace lynx {
namespace temps {

struct Reading {
  bool poolValid;
  float poolC;
  bool solarValid;
  float solarC;
  bool roofValid;
  float roofC;
  bool ambientValid;
  float ambientC;
};

bool begin();
void loop();
Reading current();

}  // namespace temps
}  // namespace lynx
