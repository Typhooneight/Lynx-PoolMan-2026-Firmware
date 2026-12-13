#pragma once
/**
 * STA + SoftAP Wi‑Fi manager for PoolMan.
 *
 * SoftAP + Lynx Devices captive portal when credentials are missing / cleared,
 * or when the RXD0 button opens a timed portal. BLE provision remains available.
 */

#include <Arduino.h>

#include "config.h"

namespace lynx {
namespace wifi {

bool begin();

/** True when NVS (or secrets.h) has a non-empty STA SSID. */
bool hasStoredSsid();

bool connectFromNvs(uint32_t timeoutMs = 20000);
bool isConnected();
void loop();

/** SoftAP + captive portal currently running. */
bool softApActive();

/**
 * Start SoftAP + captive portal for at least `durationMs`.
 * Active SoftAP clients extend the dwell past the deadline.
 * `portalLed` enables SoftAP-active LED (5 Hz / 10% on), which overrides
 * STA/server LED patterns while SoftAP is up; false leaves LED forced-off
 * after credential wipe (10s hold).
 */
void startSoftAp(uint32_t durationMs = LYNX_SOFTAP_DURATION_MS, bool portalLed = true);

/** Stop SoftAP, DNS, and portal HTTP (STA may remain connected). */
void stopSoftAp();

/**
 * While true, SoftAP is stopped and will not auto-reopen (missing-creds path).
 * Used during an active BLE central session so Wi‑Fi SoftAP does not contend
 * with GATT connect / long provision writes on ESP32-S3.
 */
void holdSoftApForBle(bool hold);

/** SoftAP SSID currently advertised (empty if inactive). */
String softApSsid();

/**
 * Ace Host `connection_status` wire value derived from SoftAP / STA / HTTPS link:
 * not_connected | connecting_wifi | wifi_connected | connecting_server |
 * connected_server | softap_active
 */
String connectionStatusWire();

}  // namespace wifi
}  // namespace lynx
