#pragma once
/**
 * PoolMan MVP control surface: pump / solar / light + name/location/timezone.
 * Temps are owned by temps module and folded into snapshots.
 */

#include <Arduino.h>

namespace lynx {
namespace pool {

enum class Mode : uint8_t {
  Off = 0,
  On = 1,
  Auto = 2,
};

struct Snapshot {
  Mode pumpMode;
  bool pumpRunning;
  Mode solarMode;
  bool solarRunning;
  bool lightOn;
  uint8_t lightLevel;  // 0..100
  String name;
  String location;
  String timezone;  // IANA id (or POSIX) for local clock / DST
  bool tempPoolValid;
  float tempPoolC;
  bool tempSolarValid;
  float tempSolarC;
  bool tempRoofValid;
  float tempRoofC;
  bool tempAmbientValid;
  float tempAmbientC;
};

bool begin();
void loop();
void restoreLastState();

void setPumpMode(Mode mode, bool persist = true);
void setSolarMode(Mode mode, bool persist = true);
void setLight(bool on, uint8_t level, bool persist = true);
void setName(const String& name);
void setLocation(const String& location);
void setTimezone(const String& timezone);

Mode pumpMode();
Mode solarMode();
bool lightOn();
uint8_t lightLevel();

Snapshot snapshot();

const char* modeToString(Mode mode);
bool modeFromString(const String& s, Mode& out);

}  // namespace pool
}  // namespace lynx
