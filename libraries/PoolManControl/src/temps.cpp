#include "temps.h"

#include <DHT.h>
#include <DallasTemperature.h>
#include <OneWire.h>

#include "config.h"
#include "pins.h"
#include "poolman_sync.h"

namespace lynx {
namespace temps {
namespace {

OneWire g_owPool(LYNX_OW_POOL_PIN);
OneWire g_owSolar(LYNX_OW_SOLAR_PIN);
DallasTemperature g_poolSensors(&g_owPool);
DallasTemperature g_solarSensors(&g_owSolar);
DHT g_dht(LYNX_DHT21_PIN, DHT21);

Reading g_reading{};
uint32_t g_lastSampleMs = 0;
bool g_ready = false;

// Roof NTC: Vishay NTCLE100E3103JB0, 10k @ 25°C, B25/85=3977, with 10k divider to 3V3.
float ntcCelsiusFromAdc(int raw) {
  lynx::sync::AppLock _poolmanLock;
  if (raw <= 0 || raw >= 4095) {
    return NAN;
  }
  const float v = (raw / 4095.0f) * 3.3f;
  // Divider: 3V3 — 10k — ADC — NTC — GND  => Rntc = 10k * v / (3.3 - v)
  if (v <= 0.05f || v >= 3.25f) {
    return NAN;
  }
  const float r = 10000.0f * v / (3.3f - v);
  const float beta = 3977.0f;
  const float t0 = 298.15f;
  const float r0 = 10000.0f;
  const float invT = (1.0f / t0) + (logf(r / r0) / beta);
  return (1.0f / invT) - 273.15f;
}

bool validTemp(float c) {
  lynx::sync::AppLock _poolmanLock;
  return !isnan(c) && c > -40.0f && c < 125.0f;
}

void sample() {
  lynx::sync::AppLock _poolmanLock;
  Reading r{};

  g_poolSensors.requestTemperatures();
  g_solarSensors.requestTemperatures();

  const float pool = g_poolSensors.getTempCByIndex(0);
  if (validTemp(pool) && pool != DEVICE_DISCONNECTED_C) {
    r.poolValid = true;
    r.poolC = pool;
  }

  const float solar = g_solarSensors.getTempCByIndex(0);
  if (validTemp(solar) && solar != DEVICE_DISCONNECTED_C) {
    r.solarValid = true;
    r.solarC = solar;
  }

  const int raw = analogRead(LYNX_ADC_THERM_PIN);
  const float roof = ntcCelsiusFromAdc(raw);
  if (validTemp(roof)) {
    r.roofValid = true;
    r.roofC = roof;
  }

  const float ambient = g_dht.readTemperature();
  if (validTemp(ambient)) {
    r.ambientValid = true;
    r.ambientC = ambient;
  }

  g_reading = r;
}

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  analogReadResolution(12);
  analogSetPinAttenuation(LYNX_ADC_THERM_PIN, ADC_11db);
  pinMode(LYNX_ADC_THERM_PIN, INPUT);

  g_poolSensors.begin();
  g_solarSensors.begin();
  g_dht.begin();

  g_ready = true;
  sample();
  g_lastSampleMs = millis();
  Serial.println(F("[temps] OneWire/NTC/DHT21 init (invalid until sensors present)"));
  return true;
}

void loop() {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  const uint32_t now = millis();
  if (now - g_lastSampleMs >= LYNX_TEMP_SAMPLE_MS) {
    g_lastSampleMs = now;
    sample();
  }
}

Reading current() {
  lynx::sync::AppLock _poolmanLock;
  return g_reading;
}

}  // namespace temps
}  // namespace lynx
