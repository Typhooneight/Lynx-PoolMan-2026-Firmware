/**
 * Lynx PoolMan 2026 — ESP32-S3 firmware
 *
 * Transport: MQTT-style HTTPS to Ace Host (not a broker).
 * Provisioning: BLE GATT and SoftAP + captive portal when Wi‑Fi creds are missing/reset.
 *
 * MVP controls: main pump Off/On/Auto, solar Off/On/Auto, pool light Off/On + level,
 * temps read-only, online + OTA, name + location + timezone (NTP → RTC UTC).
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
#include "ota_update.h"
#include "outputs.h"
#include "pool_state.h"
#include "rtc_clock.h"
#include "temps.h"
#include "tft_ui.h"
#include "wifi_manager.h"

#if defined(LYNX_HAVE_SECRETS)
#include "secrets.h"
#endif

namespace {

uint32_t g_lastHeartbeatMs = 0;
uint32_t g_lastPollMs = 0;
bool g_wasConnected = false;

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
  // No override — seed Lynx PoolMan-{last4} from factory/dev serial when empty.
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

void applyCommand(const lynx::http_api::CmdResult& cmd) {
  if (!cmd.hasCommand) {
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, cmd.payloadJson);
  if (err && cmd.payloadJson.length() > 0) {
    lynx::http_api::postCmdAck(cmd.commandId, "error", "bad_payload");
    return;
  }

  const String& op = cmd.op;
  if (op == F("set_pump")) {
    lynx::pool::Mode mode;
    const String modeStr = doc["mode"] | "";
    if (!lynx::pool::modeFromString(modeStr, mode)) {
      lynx::http_api::postCmdAck(cmd.commandId, "error", "bad_mode");
      return;
    }
    lynx::pool::setPumpMode(mode, true);
  } else if (op == F("set_solar")) {
    lynx::pool::Mode mode;
    const String modeStr = doc["mode"] | "";
    if (!lynx::pool::modeFromString(modeStr, mode)) {
      lynx::http_api::postCmdAck(cmd.commandId, "error", "bad_mode");
      return;
    }
    lynx::pool::setSolarMode(mode, true);
  } else if (op == F("set_light")) {
    const bool on = doc["on"] | false;
    uint8_t level = (uint8_t)(doc["level"] | lynx::pool::lightLevel());
    lynx::pool::setLight(on, level, true);
  } else if (op == F("set_name")) {
    lynx::pool::setName(doc["name"] | "");
  } else if (op == F("set_location")) {
    lynx::pool::setLocation(doc["location"] | "");
  } else if (op == F("set_timezone")) {
    String tz = doc["timezone"] | "";
    if (tz.length() == 0 && !doc["tz"].isNull()) {
      tz = doc["tz"].as<String>();
    }
    if (tz.length() == 0) {
      lynx::http_api::postCmdAck(cmd.commandId, "error", "bad_timezone");
      return;
    }
    lynx::pool::setTimezone(tz);
  } else if (op == F("release") || op == F("release_ownership") || op == F("clear_owner")) {
    // Remove Device / Ace Host release — clear owner, keep serial + QR.
    String qr;
    if (!doc["qr_payload"].isNull()) {
      qr = doc["qr_payload"].as<String>();
    } else if (!doc["claim"].isNull() && !doc["claim"]["qr_payload"].isNull()) {
      qr = doc["claim"]["qr_payload"].as<String>();
    } else if (!doc["qr_url"].isNull()) {
      qr = doc["qr_url"].as<String>();
    }
    if (qr.length() > 0) {
      lynx::nvs::clearOwnership(&qr);
    } else {
      lynx::nvs::clearOwnership(nullptr);
    }
    lynx::http_api::postCmdAck(cmd.commandId, "ok", nullptr);
    lynx::http_api::clearServerLink();
    return;
  } else if (op == F("ping")) {
    // State POST below acts as reply.
  } else if (op == F("ota_nudge")) {
    const lynx::ota::Outcome ota = lynx::ota::handleNudge(cmd.payloadJson);
    if (ota.result == lynx::ota::Result::Ignored) {
      lynx::http_api::postCmdAck(cmd.commandId, "ignored", ota.error);
      return;
    }
    if (ota.result == lynx::ota::Result::Error) {
      lynx::http_api::postCmdAck(cmd.commandId, "error", ota.error);
      return;
    }
    lynx::http_api::postCmdAck(cmd.commandId, "ok", nullptr);
    lynx::http_api::postLwt("reboot");
    delay(250);
    Serial.println(F("[ota] reboot into new firmware"));
    ESP.restart();
    return;
  } else {
    lynx::http_api::postCmdAck(cmd.commandId, "ignored", nullptr);
    return;
  }

  lynx::http_api::postCmdAck(cmd.commandId, "ok", nullptr);
  lynx::http_api::postState(lynx::pool::snapshot(), false);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(400);
  Serial.println();
  Serial.println(F("Lynx PoolMan 2026 firmware"));
  Serial.printf("fw=%s hw=%s type=%s\n", LYNX_FIRMWARE_VERSION, LYNX_HW_REVISION,
                LYNX_DEVICE_TYPE);

  // Durable identity/cal first (nvs_fact), then runtime Wi‑Fi/token NVS.
  lynx::factory::begin();
  lynx::nvs::begin();
  lynx::factory::migrateFromLegacyIfNeeded();
  seedDevIdentityFromSecrets();
  // First-assign default: Lynx PoolMan-{last4 factory serial} when display name empty.
  lynx::nvs::ensureDefaultDisplayName();
  lynx::factory_console::begin();

  // TFT_BL as early as possible (GPIO13 solid HIGH; reclaim from any LEDC mux).
  lynx::tft_ui::setBacklight(true);

  lynx::outputs::begin();
  lynx::temps::begin();
  lynx::nrf24::beginStub();
  lynx::pool::begin();
  lynx::pool::restoreLastState();
  lynx::tft_ui::begin();

  lynx::wifi::begin();
  const bool online = lynx::wifi::connectFromNvs();
  g_wasConnected = online;

  // BLE stays available for re-provision even when STA is up.
  lynx::ble::begin();

  lynx::http_api::begin();
  lynx::ota_auto::begin();
  if (online) {
    lynx::rtc_clock::requestSync();
    lynx::http_api::postState(lynx::pool::snapshot(), false);
    lynx::http_api::syncConnectionStatus(true);
    g_lastHeartbeatMs = millis();
  }

  Serial.printf("setup complete — BLE=%s SoftAP=%s HTTPS→Ace Host\n",
                lynx::ble::advertisedName().c_str(),
                lynx::wifi::softApActive() ? lynx::wifi::softApSsid().c_str() : "(off)");
}

void loop() {
  lynx::factory_console::loop();
  lynx::wifi::loop();
  lynx::ble::loop();
  lynx::temps::loop();
  lynx::pool::loop();
  lynx::tft_ui::loop();

  const uint32_t now = millis();
  const bool connected = lynx::wifi::isConnected();

  if (g_wasConnected && !connected) {
    Serial.println(F("[main] Wi‑Fi lost"));
  }
  if (!g_wasConnected && connected) {
    Serial.println(F("[main] Wi‑Fi restored — posting state + NTP"));
    lynx::rtc_clock::requestSync();
    lynx::http_api::postState(lynx::pool::snapshot(), false);
    lynx::http_api::syncConnectionStatus(true);
    g_lastHeartbeatMs = now;
    g_lastPollMs = now;
  }
  g_wasConnected = connected;

  // Ace Host HTTPS path: when STA is up, keep RTC UTC synced from NTP.
  lynx::rtc_clock::loopTick(connected);

  if (connected) {
    lynx::http_api::syncConnectionStatus(false);

    if (now - g_lastPollMs >= LYNX_CMD_POLL_MS) {
      g_lastPollMs = now;
      lynx::http_api::CmdResult cmd;
      if (lynx::http_api::pollCmd(cmd, LYNX_CMD_WAIT_MS) && cmd.hasCommand) {
        applyCommand(cmd);
      }
    }

    if (now - g_lastHeartbeatMs >= LYNX_HEARTBEAT_MS) {
      g_lastHeartbeatMs = now;
      lynx::http_api::postState(lynx::pool::snapshot(), true);
    }

    const lynx::ota::Outcome autoOta = lynx::ota_auto::loopTick();
    if (autoOta.result == lynx::ota::Result::OkReboot) {
      lynx::http_api::postState(lynx::pool::snapshot(), false);
      lynx::http_api::postLwt("reboot");
      delay(250);
      Serial.println(F("[ota-auto] reboot into new firmware"));
      ESP.restart();
    }
  }

  delay(10);
}
