#pragma once
/**
 * PoolMan FreeRTOS runtime.
 *
 * Task ownership (ESP32-S3 dual core):
 *   pm_io      core 1  GPIO21 LED tick is inside wifi::loop on pm_net;
 *                      this task owns factory UART/CDC console only.
 *   pm_control core 1  temps sample + pump/solar/light Auto
 *   pm_ui      core 1  TFT + touch (SPI)
 *   pm_net     core 0  Wi‑Fi/SoftAP/portal, NTP, Ace Host HTTPS, OTA, heartbeat
 *   pm_ble     core 0  NimBLE loop (GAP restart, status JSON, deferred reboot)
 *
 * Cross-task flags (set from any task, consumed by the owner):
 *   requestStatePublish  — TFT/cmd wants POST /api/device/state
 *   requestQrRefresh     — FACTORY_SET updated claim QR while overlay may be open
 *   requestNtpSync       — STA restored
 */

#include <Arduino.h>

#include "http_device_api.h"

namespace lynx {
namespace runtime {

void begin();

void requestStatePublish();
bool takeStatePublish();

void requestQrRefresh();
bool takeQrRefresh();

void applyCommand(const http_api::CmdResult& cmd);

}  // namespace runtime
}  // namespace lynx
