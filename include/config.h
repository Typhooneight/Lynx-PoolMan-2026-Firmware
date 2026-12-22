#pragma once
/**
 * Compile-time defaults. Runtime Wi‑Fi/tokens in nvs_store; durable serial/QR/cal
 * in factory_store (nvs_fact partition). No Wi‑Fi passwords or device tokens here.
 */

#ifndef LYNX_FIRMWARE_VERSION
#define LYNX_FIRMWARE_VERSION "0.1.20"
#endif

#ifndef LYNX_HW_REVISION
#define LYNX_HW_REVISION "esp32s3-poolman-v1"
#endif

#ifndef LYNX_DEVICE_TYPE
#define LYNX_DEVICE_TYPE "lynx_poolman"
#endif

/**
 * Short product token for SoftAP SSID only (Wi‑Fi SSID length / readability).
 * SoftAP: `{LYNX_PRODUCT_NAME}-{last4}` e.g. PoolMan-F8B8.
 */
#ifndef LYNX_PRODUCT_NAME
#define LYNX_PRODUCT_NAME "PoolMan"
#endif

/**
 * Product human name for BLE GAP advertise + default display name.
 * BLE / display: `{LYNX_PRODUCT_LABEL}-{last4 of serial}` e.g. Lynx PoolMan-EGQW.
 * Matches Ace Host `Provisioning::defaultDisplayName` for lynx_poolman and iOS
 * BLEProvisionClient name matching (LL-70).
 */
#ifndef LYNX_PRODUCT_LABEL
#define LYNX_PRODUCT_LABEL "Lynx PoolMan"
#endif

/** Default Ace Host API base (no trailing slash, no /api suffix). Overridable via BLE / NVS / secrets.h. */
#ifndef LYNX_DEFAULT_API_BASE
#define LYNX_DEFAULT_API_BASE "https://www.typhooneight.com/lynxdevices"
#endif

/**
 * This product’s public GitHub firmware repo (owner/name).
 * Auto OTA polls Releases here when Ace Host has no pin/hold/force target.
 */
#ifndef LYNX_FIRMWARE_GITHUB_OWNER
#define LYNX_FIRMWARE_GITHUB_OWNER "Typhooneight"
#endif
#ifndef LYNX_FIRMWARE_GITHUB_REPO
#define LYNX_FIRMWARE_GITHUB_REPO "Lynx-PoolMan-2026-Firmware"
#endif

/** Delay after STA up before first Auto GitHub OTA check (ms). */
#ifndef LYNX_OTA_AUTO_FIRST_MS
#define LYNX_OTA_AUTO_FIRST_MS 120000
#endif

/** Success interval between Auto GitHub OTA checks (ms) — rate-limit. */
#ifndef LYNX_OTA_AUTO_INTERVAL_MS
#define LYNX_OTA_AUTO_INTERVAL_MS 21600000
#endif

/** Retry delay after a soft Auto OTA failure (ms). */
#ifndef LYNX_OTA_AUTO_RETRY_MS
#define LYNX_OTA_AUTO_RETRY_MS 3600000
#endif

/** Payload schema version (mqtt-style-http-api). */
#define LYNX_API_PAYLOAD_V 1

/**
 * BLE GAP advertised name prefix — `{LYNX_PRODUCT_LABEL}-`.
 * Kept as a literal for tooling/docs that expect a compile-time prefix string;
 * advertiser builds `LYNX_PRODUCT_LABEL` + "-" + last4 so label and GAP stay aligned.
 */
#define LYNX_BLE_NAME_PREFIX "Lynx PoolMan-"

/** Heartbeat interval while STA connected (ms) — API recommends ~30s. */
#define LYNX_HEARTBEAT_MS 30000

/** Short-poll interval for GET /api/device/cmd when idle (ms). */
#define LYNX_CMD_POLL_MS 2000

/** Long-poll wait_ms query (0 = short poll). */
#define LYNX_CMD_WAIT_MS 0

/**
 * After boot, leave RXD0 (GPIO44) as UART0 RX so Admin CP210x can send
 * FACTORY_SET. SoftAP button pinMode arms after this window (ms).
 */
#ifndef LYNX_FACTORY_UART_WINDOW_MS
#define LYNX_FACTORY_UART_WINDOW_MS 120000UL
#endif

/** Hold USER button (RXD0) this long to open SoftAP + captive portal (ms). */
#define LYNX_WIFI_PORTAL_HOLD_MS 3000

/** Hold USER button this long to clear Wi‑Fi NVS and force SoftAP (ms). */
#define LYNX_WIFI_RESET_HOLD_MS 10000

/** SoftAP / captive portal dwell when started by button or missing creds (ms). */
#define LYNX_SOFTAP_DURATION_MS (5UL * 60UL * 1000UL)

/**
 * When Wi‑Fi credentials are missing at boot, delay SoftAP so BLE GATT can
 * advertise/connect without SoftAP radio contention on ESP32-S3. SoftAP still
 * opens after this window (or sooner on RXD0 / failed STA join).
 */
#ifndef LYNX_BLE_SOFTAP_DEFER_MS
#define LYNX_BLE_SOFTAP_DEFER_MS 45000UL
#endif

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

/**
 * Default IANA timezone (Andrew / AU). Mapped to POSIX TZ with DST rules in rtc_clock.
 * Overridable via NVS / BLE provision / Ace Host set_timezone.
 */
#ifndef LYNX_DEFAULT_TIMEZONE
#define LYNX_DEFAULT_TIMEZONE "Australia/Sydney"
#endif

/** POSIX TZ for Australia/Sydney (southern-hemisphere DST). Used by configTzTime. */
#ifndef LYNX_DEFAULT_TIMEZONE_POSIX
#define LYNX_DEFAULT_TIMEZONE_POSIX "AEST-10AEDT,M10.1.0,M4.1.0/3"
#endif

/** Primary / secondary NTP hosts (UDP 123) when STA is up. */
#ifndef LYNX_NTP_SERVER_1
#define LYNX_NTP_SERVER_1 "pool.ntp.org"
#endif
#ifndef LYNX_NTP_SERVER_2
#define LYNX_NTP_SERVER_2 "time.google.com"
#endif

/** Wait for first SNTP sample (ms). */
#ifndef LYNX_NTP_TIMEOUT_MS
#define LYNX_NTP_TIMEOUT_MS 12000UL
#endif

/** Retry after a failed NTP attempt (ms). */
#ifndef LYNX_NTP_RETRY_MS
#define LYNX_NTP_RETRY_MS 60000UL
#endif

/** Re-sync interval after a successful NTP write (ms). */
#ifndef LYNX_NTP_RESYNC_MS
#define LYNX_NTP_RESYNC_MS (6UL * 60UL * 60UL * 1000UL)
#endif

/** Light level percent. */
#define LYNX_LIGHT_LEVEL_MAX 100

/** Temp sample interval (ms). */
#define LYNX_TEMP_SAMPLE_MS 5000

/** Solar Auto: open solar when roof ≥ pool + this delta (°C). */
#define LYNX_SOLAR_AUTO_DELTA_C 4.0f

/** Solar Auto: close when roof ≤ pool + this delta (°C). */
#define LYNX_SOLAR_AUTO_CLOSE_DELTA_C 1.0f
