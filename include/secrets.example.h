#pragma once
/**
 * Copy to secrets.h for local STA smoke tests against Ace Host.
 * secrets.h is gitignored — never commit real Wi‑Fi or device tokens.
 *
 * Production path: claim → BLE write {wifi_ssid, wifi_password, device_token, api_base}.
 * Lab boards may skip BLE by defining Wi‑Fi + token here.
 *
 * api_base must be the app root (no trailing slash), NOT .../api:
 *   https://www.typhooneight.com/lynx_led
 * (Path cutover to /lynxdevices coordinates with LED Project.)
 */

// #define LYNX_DEV_WIFI_SSID "your-ssid"
// #define LYNX_DEV_WIFI_PASS "your-password"
// #define LYNX_DEV_DEVICE_ID "aaaaaaaa-bbbb-cccc-dddd-eeeeeeeeeeee"
// #define LYNX_DEV_DEVICE_TOKEN "replace-with-provisioned-token"
// #define LYNX_DEV_API_BASE "https://www.typhooneight.com/lynx_led"
// #define LYNX_DEV_SERIAL "PMAN-SMOKE01"
// Optional override; omit to get default Lynx PoolMan-{last4 of serial}.
// #define LYNX_DEV_NAME "Lynx PoolMan-SMO1"
// #define LYNX_DEV_LOCATION "Backyard"
// Optional IANA timezone (default Australia/Sydney). Also set via BLE / Ace Host.
// #define LYNX_DEV_TIMEZONE "Australia/Sydney"
