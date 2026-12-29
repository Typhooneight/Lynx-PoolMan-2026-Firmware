#include "outputs.h"

#include "pins.h"
#include "poolman_sync.h"

namespace lynx {
namespace outputs {
namespace {

bool g_ready = false;

uint32_t dutyFromPercent(uint8_t levelPercent) {
  lynx::sync::AppLock _poolmanLock;
  if (levelPercent > 100) {
    levelPercent = 100;
  }
  const uint32_t maxDuty = (1u << LYNX_LIGHT_LEDC_RES_BITS) - 1u;
  return (maxDuty * (uint32_t)levelPercent) / 100u;
}

}  // namespace

bool begin() {
  lynx::sync::AppLock _poolmanLock;
  pinMode(LYNX_SSR_MAIN_PIN, OUTPUT);
  digitalWrite(LYNX_SSR_MAIN_PIN, LOW);
  pinMode(LYNX_SSR_SOLAR_PIN, OUTPUT);
  digitalWrite(LYNX_SSR_SOLAR_PIN, LOW);

  ledcSetup(LYNX_LIGHT_LEDC_CHANNEL, LYNX_LIGHT_LEDC_FREQ_HZ, LYNX_LIGHT_LEDC_RES_BITS);
  ledcAttachPin(LYNX_LIGHT_PWM_PIN, LYNX_LIGHT_LEDC_CHANNEL);
  ledcWrite(LYNX_LIGHT_LEDC_CHANNEL, 0);

  g_ready = true;
  Serial.println(F("[outputs] SSR main/solar + light PWM ready"));
  return true;
}

void setMainPump(bool on) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  digitalWrite(LYNX_SSR_MAIN_PIN, on ? HIGH : LOW);
}

void setSolarPump(bool on) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  digitalWrite(LYNX_SSR_SOLAR_PIN, on ? HIGH : LOW);
}

void setLight(bool on, uint8_t levelPercent) {
  lynx::sync::AppLock _poolmanLock;
  if (!g_ready) {
    return;
  }
  ledcWrite(LYNX_LIGHT_LEDC_CHANNEL, on ? dutyFromPercent(levelPercent) : 0);
}

}  // namespace outputs
}  // namespace lynx
