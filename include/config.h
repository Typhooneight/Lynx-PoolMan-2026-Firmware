#pragma once
/**
 * Compile-time defaults. Runtime Wi‑Fi/tokens in nvs_store; durable serial/QR/cal
 * in factory_store (nvs_fact partition). No Wi‑Fi passwords or device tokens here.
 */

#ifndef LYNX_FIRMWARE_VERSION
#define LYNX_FIRMWARE_VERSION "0.1.7"
#endif

#ifndef LYNX_HW_REVISION
#define LYNX_HW_REVISION "esp32s3-poolman-v1"
#endif

#ifndef LYNX_DEVICE_TYPE
#define LYNX_DEVICE_TYPE "lynx_poolman"
#endif

/** Default Ace Host API base (no trailing slash, no /api suffix). Overridable via BLE / NVS / secrets.h. */
#ifndef LYNX_DEFAULT_API_BASE
#define LYNX_DEFAULT_API_BASE "https://www.typhooneight.com/lynx_led"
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

/** Hold USER button this long to clear Wi‑Fi (+ token optional) and reboot (ms). */
#define LYNX_WIFI_RESET_HOLD_MS 4000

/** Rapid status LED blink before restart after Wi‑Fi reset (ms). */
#define LYNX_WIFI_RESET_SIGNAL_MS 1200

/** Light level percent. */
#define LYNX_LIGHT_LEVEL_MAX 100

/** Temp sample interval (ms). */
#define LYNX_TEMP_SAMPLE_MS 5000

/** Solar Auto: open solar when roof ≥ pool + this delta (°C). */
#define LYNX_SOLAR_AUTO_DELTA_C 4.0f

/** Solar Auto: close when roof ≤ pool + this delta (°C). */
#define LYNX_SOLAR_AUTO_CLOSE_DELTA_C 1.0f
