#pragma once
/**
 * SoftAP captive portal — Pool Man branded, Lynx Devices design language.
 * Serves scan / connect / save / exit over HTTP with DNS catch-all redirect.
 */

#include <Arduino.h>
#include <IPAddress.h>

namespace lynx {
namespace portal {

bool begin(const IPAddress& apIp);
void loop();
void end();

bool isActive();

/** Last STA join attempt from the portal (for /status). */
enum class JoinState : uint8_t { Idle, Joining, Ok, Fail };
JoinState joinState();
String joinMessage();
String pendingSsid();
String pendingPass();
void clearPending();

/** Set by Exit handler — wifi_manager should stop SoftAP. */
bool exitRequested();
void clearExitRequest();

/** Set by Save handler after a successful join — wifi_manager persists NVS. */
bool saveRequested();
void clearSaveRequest();

}  // namespace portal
}  // namespace lynx
