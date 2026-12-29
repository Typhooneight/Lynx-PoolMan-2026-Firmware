/**
 * Lynx PoolMan 2026 — ESP32-S3 Arduino IDE sketch
 *
 * Transport: MQTT-style HTTPS to Ace Host (not a broker).
 * Provisioning: BLE GATT and SoftAP + captive portal when Wi‑Fi creds are missing/reset.
 *
 * MVP controls: main pump Off/On/Auto, solar Off/On/Auto, pool light Off/On + level,
 * temps read-only, online + OTA, name + location + timezone (NTP → RTC UTC).
 *
 * Open this folder in Arduino IDE after installing libraries/ (see README).
 * Board: ESP32S3 Dev Module, 16MB flash, OPI PSRAM, USB CDC On Boot.
 */

#include <Arduino.h>
#include <ArduinoJson.h>

#include "ble_provisioner.h"
#include "config.h"
#include "factory_console.h"
#include "factory_store.h"
#include "http_device_api.h"
#include "nrf24_stub.h"
#include "nvs_store.h"
#include "ota_auto_check.h"
#include "outputs.h"
#include "pool_state.h"
#include "poolman_runtime.h"
#include "poolman_sync.h"
#include "rtc_clock.h"
#include "temps.h"
#include "tft_ui.h"
#include "wifi_manager.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace {

void seedDevIdentityFromSecrets() {
#if defined(LYNX_HAVE_SECRETS)
#if defined(LYNX_DEV_DEVICE_ID)
  lynx::nvs::setDeviceId(LYNX_DEV_DEVICE_ID);
#endif
#if defined(LYNX_DEV_DEVICE_TOKEN)
  lynx::nvs::setDeviceToken(LYNX_DEV_DEVICE_TOKEN);
#endif
#if defined(LYNX_DEV_API_BASE)
  lynx::nvs::setApiBase(LYNX_DEV_API_BASE);
#else
  lynx::nvs::setApiBase(LYNX_DEFAULT_API_BASE);
#endif
#if defined(LYNX_DEV_SERIAL)
  lynx::nvs::setSerial(LYNX_DEV_SERIAL);
#endif
#if defined(LYNX_DEV_WIFI_SSID) && defined(LYNX_DEV_WIFI_PASS)
  lynx::nvs::setWifi(LYNX_DEV_WIFI_SSID, LYNX_DEV_WIFI_PASS);
#endif
#if defined(LYNX_DEV_NAME)
  lynx::nvs::setDisplayName(LYNX_DEV_NAME);
#else
  lynx::nvs::ensureDefaultDisplayName();
#endif
#if defined(LYNX_DEV_LOCATION)
  lynx::nvs::setLocation(LYNX_DEV_LOCATION);
#endif
#if defined(LYNX_DEV_TIMEZONE)
  lynx::nvs::setTimezone(LYNX_DEV_TIMEZONE);
#endif
  lynx::nvs::setOwnerBound(true);
#endif
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println();
  Serial.println(F("Lynx PoolMan 2026 firmware"));
  Serial.printf("fw=%s hw=%s type=%s\n", LYNX_FIRMWARE_VERSION, LYNX_HW_REVISION,
                LYNX_DEVICE_TYPE);

  lynx::sync::begin();

  lynx::factory::begin();
  lynx::nvs::begin();
  lynx::factory::migrateFromLegacyIfNeeded();
  seedDevIdentityFromSecrets();
  lynx::nvs::ensureDefaultDisplayName();
  lynx::factory_console::begin();

  lynx::tft_ui::setBacklight(true);

  lynx::outputs::begin();
  lynx::temps::begin();
  lynx::nrf24::beginStub();
  lynx::pool::begin();
  lynx::pool::restoreLastState();
  lynx::tft_ui::begin();

  lynx::wifi::begin();
  const bool online = lynx::wifi::connectFromNvs();

  lynx::ble::begin();

  lynx::http_api::begin();
  lynx::ota_auto::begin();
  if (online) {
    lynx::rtc_clock::requestSync();
    lynx::http_api::postState(lynx::pool::snapshot(), false);
    lynx::http_api::syncConnectionStatus(true);
  }

  Serial.printf("setup complete — BLE=%s SoftAP=%s HTTPS→Ace Host\n",
                lynx::ble::advertisedName().c_str(),
                lynx::wifi::softApActive() ? lynx::wifi::softApSsid().c_str() : "(off)");

  lynx::runtime::begin();
}

void loop() {
  // Work runs on FreeRTOS tasks started in setup(). Keep the Arduino loop idle.
  delay(1000);
}
