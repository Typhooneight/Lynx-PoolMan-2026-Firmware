#pragma once
/**
 * MQTT-style HTTPS client for Ace Host (not a broker).
 * Paths under api_base:
 *   POST /api/device/state
 *   GET  /api/device/cmd?wait_ms=&limit=
 *   POST /api/device/cmd/ack
 *   POST /api/device/lwt
 *   POST /api/device/connection-status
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

/** Ace Host HTTPS session for Wi‑Fi status LED selection. */
enum class ServerLink : uint8_t {
  None = 0,       /**< No STA / no device_id+token — LED uses Wi‑Fi-only patterns. */
  Connecting,     /**< Identity present; session not yet (or no longer) healthy. */
  Connected,      /**< Recent successful HTTPS exchange with Ace Host. */
};

bool begin();
bool postState(const pool::Snapshot& snap, bool heartbeat);
bool pollCmd(CmdResult& out, uint16_t waitMs = 0);
bool postCmdAck(const String& commandId, const char* result, const char* errorMsg = nullptr);
bool postLwt(const char* reason = "shutdown");

/**
 * POST /api/device/connection-status when the wire value changes.
 * Safe to call frequently; dedupes identical consecutive statuses.
 */
bool syncConnectionStatus(bool force = false);

/** True when NVS has both device_id and device_token. */
bool hasDeviceIdentity();

/** Current Ace Host link state (Wi‑Fi status LED). */
ServerLink serverLink();

/** Clear Connected hold (e.g. after STA drop). */
void clearServerLink();

}  // namespace http_api
}  // namespace lynx
