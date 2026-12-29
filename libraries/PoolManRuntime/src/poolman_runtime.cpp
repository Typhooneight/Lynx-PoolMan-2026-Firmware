#include "poolman_runtime.h"

#include <ArduinoJson.h>
#include <WiFi.h>

#include "ble_provisioner.h"
#include "config.h"
#include "factory_console.h"
#include "http_device_api.h"
#include "nvs_store.h"
#include "ota_auto_check.h"
#include "ota_update.h"
#include "pool_state.h"
#include "poolman_sync.h"
#include "rtc_clock.h"
#include "temps.h"
#include "tft_ui.h"
#include "wifi_manager.h"

namespace lynx {
namespace runtime {
namespace {

volatile bool g_statePublish = false;
volatile bool g_qrRefresh = false;
portMUX_TYPE g_flagMux = portMUX_INITIALIZER_UNLOCKED;

uint32_t g_lastHeartbeatMs = 0;
uint32_t g_lastPollMs = 0;
bool g_wasConnected = false;

void flagSet(volatile bool& flag) {
  portENTER_CRITICAL(&g_flagMux);
  flag = true;
  portEXIT_CRITICAL(&g_flagMux);
}

bool flagTake(volatile bool& flag) {
  portENTER_CRITICAL(&g_flagMux);
  const bool v = flag;
  flag = false;
  portEXIT_CRITICAL(&g_flagMux);
  return v;
}

void rebootAfterOta(const char* tag) {
  http_api::postState(pool::snapshot(), false);
  http_api::postLwt("reboot");
  delay(250);
  Serial.printf("%s reboot into new firmware\n", tag);
  ESP.restart();
}

void netTick() {
  wifi::loop();

  const uint32_t now = millis();
  const bool connected = wifi::isConnected();

  if (g_wasConnected && !connected) {
    Serial.println(F("[main] Wi‑Fi lost"));
  }
  if (!g_wasConnected && connected) {
    Serial.println(F("[main] Wi‑Fi restored — posting state + NTP"));
    rtc_clock::requestSync();
    http_api::postState(pool::snapshot(), false);
    http_api::syncConnectionStatus(true);
    g_lastHeartbeatMs = now;
    g_lastPollMs = now;
  }
  g_wasConnected = connected;

  rtc_clock::loopTick(connected);

  if (connected) {
    http_api::syncConnectionStatus(false);

    if (takeStatePublish()) {
      http_api::postState(pool::snapshot(), false);
    }

    if (now - g_lastPollMs >= LYNX_CMD_POLL_MS) {
      g_lastPollMs = now;
      http_api::CmdResult cmd;
      if (http_api::pollCmd(cmd, LYNX_CMD_WAIT_MS) && cmd.hasCommand) {
        applyCommand(cmd);
      }
    }

    if (now - g_lastHeartbeatMs >= LYNX_HEARTBEAT_MS) {
      g_lastHeartbeatMs = now;
      http_api::postState(lynx::pool::snapshot(), true);
    }

    const ota::Outcome autoOta = ota_auto::loopTick();
    if (autoOta.result == ota::Result::OkReboot) {
      rebootAfterOta("[ota-auto]");
    }
  }
}

void taskConsole(void*) {
  for (;;) {
    factory_console::loop();
    vTaskDelay(pdMS_TO_TICKS(15));
  }
}

void taskControl(void*) {
  for (;;) {
    temps::loop();
    pool::loop();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

void taskUi(void*) {
  for (;;) {
    if (takeQrRefresh()) {
      tft_ui::refreshClaimQrOverlayIfOpen();
    }
    tft_ui::loop();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

void taskNet(void*) {
  for (;;) {
    netTick();
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

void taskBle(void*) {
  for (;;) {
    ble::loop();
    vTaskDelay(pdMS_TO_TICKS(20));
  }
}

}  // namespace

void requestStatePublish() { flagSet(g_statePublish); }

bool takeStatePublish() { return flagTake(g_statePublish); }

void requestQrRefresh() { flagSet(g_qrRefresh); }

bool takeQrRefresh() { return flagTake(g_qrRefresh); }

void applyCommand(const http_api::CmdResult& cmd) {
  if (!cmd.hasCommand) {
    return;
  }

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, cmd.payloadJson);
  if (err && cmd.payloadJson.length() > 0) {
    http_api::postCmdAck(cmd.commandId, "error", "bad_payload");
    return;
  }

  const String& op = cmd.op;
  if (op == F("set_pump")) {
    pool::Mode mode;
    const String modeStr = doc["mode"] | "";
    if (!pool::modeFromString(modeStr, mode)) {
      http_api::postCmdAck(cmd.commandId, "error", "bad_mode");
      return;
    }
    pool::setPumpMode(mode, true);
  } else if (op == F("set_solar")) {
    pool::Mode mode;
    const String modeStr = doc["mode"] | "";
    if (!pool::modeFromString(modeStr, mode)) {
      http_api::postCmdAck(cmd.commandId, "error", "bad_mode");
      return;
    }
    pool::setSolarMode(mode, true);
  } else if (op == F("set_light")) {
    const bool on = doc["on"] | false;
    uint8_t level = (uint8_t)(doc["level"] | pool::lightLevel());
    pool::setLight(on, level, true);
  } else if (op == F("set_name")) {
    pool::setName(doc["name"] | "");
  } else if (op == F("set_location")) {
    pool::setLocation(doc["location"] | "");
  } else if (op == F("set_timezone")) {
    String tz = doc["timezone"] | "";
    if (tz.length() == 0 && !doc["tz"].isNull()) {
      tz = doc["tz"].as<String>();
    }
    if (tz.length() == 0) {
      http_api::postCmdAck(cmd.commandId, "error", "bad_timezone");
      return;
    }
    pool::setTimezone(tz);
  } else if (op == F("release") || op == F("release_ownership") || op == F("clear_owner")) {
    String qr;
    if (!doc["qr_payload"].isNull()) {
      qr = doc["qr_payload"].as<String>();
    } else if (!doc["claim"].isNull() && !doc["claim"]["qr_payload"].isNull()) {
      qr = doc["claim"]["qr_payload"].as<String>();
    } else if (!doc["qr_url"].isNull()) {
      qr = doc["qr_url"].as<String>();
    }
    if (qr.length() > 0) {
      nvs::clearOwnership(&qr);
    } else {
      nvs::clearOwnership(nullptr);
    }
    http_api::postCmdAck(cmd.commandId, "ok", nullptr);
    http_api::clearServerLink();
    requestQrRefresh();
    return;
  } else if (op == F("ping")) {
    // State POST below acts as reply.
  } else if (op == F("ota_nudge")) {
    const ota::Outcome otaOut = ota::handleNudge(cmd.payloadJson);
    if (otaOut.result == ota::Result::Ignored) {
      http_api::postCmdAck(cmd.commandId, "ignored", otaOut.error);
      return;
    }
    if (otaOut.result == ota::Result::Error) {
      http_api::postCmdAck(cmd.commandId, "error", otaOut.error);
      return;
    }
    http_api::postCmdAck(cmd.commandId, "ok", nullptr);
    http_api::postLwt("reboot");
    delay(250);
    Serial.println(F("[ota] reboot into new firmware"));
    ESP.restart();
    return;
  } else {
    http_api::postCmdAck(cmd.commandId, "ignored", nullptr);
    return;
  }

  http_api::postCmdAck(cmd.commandId, "ok", nullptr);
  http_api::postState(pool::snapshot(), false);
}

void begin() {
  sync::begin();

  xTaskCreatePinnedToCore(taskConsole, "pm_io", 6144, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(taskControl, "pm_control", 6144, nullptr, 3, nullptr, 1);
  xTaskCreatePinnedToCore(taskUi, "pm_ui", 12288, nullptr, 2, nullptr, 1);
  xTaskCreatePinnedToCore(taskNet, "pm_net", 16384, nullptr, 3, nullptr, 0);
  xTaskCreatePinnedToCore(taskBle, "pm_ble", 8192, nullptr, 2, nullptr, 0);

  g_wasConnected = wifi::isConnected();
  g_lastHeartbeatMs = millis();
  g_lastPollMs = millis();

  Serial.println(F("[runtime] FreeRTOS tasks: pm_io pm_control pm_ui pm_net pm_ble"));
}

}  // namespace runtime
}  // namespace lynx
