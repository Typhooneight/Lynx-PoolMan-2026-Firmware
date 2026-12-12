#pragma once
/**
 * MQTT-style HTTPS client for Ace Host (not a broker).
 * Paths under api_base:
 *   POST /api/device/state
 *   GET  /api/device/cmd?wait_ms=&limit=
 *   POST /api/device/cmd/ack
 *   POST /api/device/lwt
 *
 * Auth: Authorization: Bearer <device_token> + X-Device-Id
 *       (also sends X-Device-Token as firmware fallback).
 */

#include <Arduino.h>
#include "pool_state.h"

namespace lynx {
namespace http_api {

struct CmdResult {
  bool hasCommand;
  String commandId;
  String op;
  String payloadJson;
};

bool begin();
bool postState(const pool::Snapshot& snap, bool heartbeat);
bool pollCmd(CmdResult& out, uint16_t waitMs = 0);
bool postCmdAck(const String& commandId, const char* result, const char* errorMsg = nullptr);
bool postLwt(const char* reason = "shutdown");

}  // namespace http_api
}  // namespace lynx
