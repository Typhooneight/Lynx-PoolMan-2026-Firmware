#pragma once
/**
 * Compile-time defaults. Runtime Wi‑Fi/tokens in nvs_store; durable serial/QR/cal
 * in factory_store (nvs_fact partition). No Wi‑Fi passwords or device tokens here.
 */

#ifndef LYNX_FIRMWARE_VERSION
#define LYNX_FIRMWARE_VERSION "0.1.13"
#endif

#ifndef LYNX_HW_REVISION
#define LYNX_HW_REVISION "esp32s3-poolman-v1"
#endif

#ifndef LYNX_DEVICE_TYPE
#define LYNX_DEVICE_TYPE "lynx_poolman"
#endif

/**
 * Product firmware GitHub repo for auto OTA (matches Ace Host FirmwareReposStore
 * for device_type lynx_poolman). Public Releases only — no token on device.
 */
#ifndef LYNX_FIRMWARE_GITHUB_OWNER
#define LYNX_FIRMWARE_GITHUB_OWNER "Typhooneight"
#endif
#ifndef LYNX_FIRMWARE_GITHUB_REPO
#define LYNX_FIRMWARE_GITHUB_REPO "Lynx-PoolMan-2026-Firmware"
#endif

/** Device-side GitHub Releases auto-check (HTTPS + sha256). Admin ota_nudge still works. */
#ifndef LYNX_OTA_AUTO_ENABLED
#define LYNX_OTA_AUTO_ENABLED 1
#endif
/** First auto-check after boot (ms) — wait for Wi‑Fi / SoftAP settle. */
#ifndef LYNX_OTA_AUTO_BOOT_DELAY_MS
#define LYNX_OTA_AUTO_BOOT_DELAY_MS (3UL * 60UL * 1000UL)
#endif
/** Minimum interval between auto-check attempts while STA is up (ms). */
#ifndef LYNX_OTA_AUTO_INTERVAL_MS
#define LYNX_OTA_AUTO_INTERVAL_MS (6UL * 60UL * 60UL * 1000UL)
#endif

/**
 * Short product token for SoftAP SSID only (Wi‑Fi SSID length / readability).
 * SoftAP: `{LYNX_PRODUCT_NAME}-{last4}` e.g. PoolMan-F8B8.
 * BLE advertise stays `LYNX_BLE_NAME_PREFIX` + last4 for Ace Host claim matching.
 */
#ifndef LYNX_PRODUCT_NAME
#define LYNX_PRODUCT_NAME "PoolMan"
#endif

/**
 * Ace Host / iOS default display name label (product human name).
 * Display: `{LYNX_PRODUCT_LABEL}-{last4 of serial}` e.g. Lynx PoolMan-A3F2.
 * Matches Ace Host `Provisioning::defaultDisplayName` for lynx_poolman.
 */
#ifndef LYNX_PRODUCT_LABEL
#define LYNX_PRODUCT_LABEL "Lynx PoolMan"
#endif

/** Default Ace Host API base (no trailing slash, no /api suffix). Overridable via BLE / NVS / secrets.h. */
#ifndef LYNX_DEFAULT_API_BASE
#define LYNX_DEFAULT_API_BASE "https://www.typhooneight.com/lynxdevices"
#endif

/** Payload schema version (mqtt-style-http-api). */
#define LYNX_API_PAYLOAD_V 1

/** BLE advertised name prefix — must match Ace Host claim `ble_name_prefix`. */
#define LYNX_BLE_NAME_PREFIX "Lynx-"

/** Heartbeat interval while STA connected (ms) — API recommends ~30s. */
#define LYNX_HEARTBEAT_MS 30000

/** Short-poll interval for GET /api/device/cmd when idle (ms). */
#define LYNX_CMD_POLL_MS 2000

/** Long-poll wait_ms query (0 = short poll). */
#define LYNX_CMD_WAIT_MS 0

/** Hold USER button (RXD0) this long to open SoftAP + captive portal (ms). */
#define LYNX_WIFI_PORTAL_HOLD_MS 3000

/** Hold USER button this long to clear Wi‑Fi NVS and force SoftAP (ms). */
#define LYNX_WIFI_RESET_HOLD_MS 10000

/** SoftAP / captive portal dwell when started by button or missing creds (ms). */
#define LYNX_SOFTAP_DURATION_MS (5UL * 60UL * 1000UL)

/**
 * Wi‑Fi status LED (GPIO21) patterns — Andrew policy 2026-12-13.
 * SoftAP-active overrides STA/server patterns while portal SoftAP LED is enabled.
 */
/** Connecting to Wi‑Fi: 0.25 Hz, 5% on / 95% off. */
#define LYNX_LED_WIFI_CONNECTING_PERIOD_MS 4000
#define LYNX_LED_WIFI_CONNECTING_ON_MS 200
/** Wi‑Fi connected (no Ace Host session yet): 1 Hz, 5% on / 95% off. */
#define LYNX_LED_WIFI_UP_PERIOD_MS 1000
#define LYNX_LED_WIFI_UP_ON_MS 50
/** Connecting to Ace Host: 1 Hz, 50% on / 50% off. */
#define LYNX_LED_SERVER_CONNECTING_PERIOD_MS 1000
#define LYNX_LED_SERVER_CONNECTING_ON_MS 500
/** SoftAP active: 5 Hz, 10% on / 90% off (period 200 ms, on 20 ms). */
#define LYNX_SOFTAP_LED_PERIOD_MS 200
#define LYNX_SOFTAP_LED_ON_MS 20

/**
 * Keep “Connected to Server” LED after a successful HTTPS exchange for this long
 * without another success (covers heartbeat + poll gaps).
 */
#define LYNX_SERVER_LINK_HOLD_MS (LYNX_HEARTBEAT_MS * 3UL)

/** SoftAP channel (1–11). */
#define LYNX_SOFTAP_CHANNEL 1

/** SoftAP max STA clients. */
#define LYNX_SOFTAP_MAX_CLIENTS 4

/** Light level percent. */
#define LYNX_LIGHT_LEVEL_MAX 100

/** Temp sample interval (ms). */
#define LYNX_TEMP_SAMPLE_MS 5000

/** Solar Auto: open solar when roof ≥ pool + this delta (°C). */
#define LYNX_SOLAR_AUTO_DELTA_C 4.0f

/** Solar Auto: close when roof ≤ pool + this delta (°C). */
#define LYNX_SOLAR_AUTO_CLOSE_DELTA_C 1.0f
