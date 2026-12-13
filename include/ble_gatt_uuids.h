#pragma once
/**
 * Lynx PoolMan BLE GATT UUIDs — shared constants for firmware + iOS.
 *
 * Advertised name: Lynx-{last4 of serial} (Ace Host claim ble_name_prefix = "Lynx-").
 * Provision write payload (UTF-8 JSON):
 *   {
 *     "wifi_ssid": "...",
 *     "wifi_password": "...",
 *     "device_token": "...",
 *     "api_base": "https://www.typhooneight.com/lynx_led"   // optional
 *   }
 *
 * Optional keys (stored when present): "device_id", "serial", "name", "location".
 * Prefer Factory characteristic for serial/QR (write-once identity); Provision
 * serial is accepted only when factory serial is still empty.
 *
 * Factory characteristic (read/write) UTF-8 JSON — Admin pre-provisioning:
 *   Write: { "serial":"…", "qr_url":"https://…/claim?…", "device_id":"…" }
 *   Read:  { "serial":"…", "qr_url":"…", "device_id":"…", "has_cal":bool, "fw":"…" }
 * SoftAP captive portal is also available when Wi‑Fi creds are missing/reset.
 *
 * Status characteristic (read/notify) UTF-8 JSON:
 *   {
 *     "v": 1,
 *     "serial": "...",
 *     "device_id": "...",
 *     "device_type": "lynx_poolman",
 *     "fw": "0.1.0",
 *     "has_wifi": true|false,
 *     "wifi_connected": true|false,
 *     "has_token": true|false,
 *     "provisioning": "idle|ready|joining|done|error"
 *   }
 *
 * iOS CoreBluetooth: mirror these UUID strings exactly (case-insensitive).
 */

// Lynx PoolMan Provisioning service
#define LYNX_BLE_SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"

// Status — Read + Notify
#define LYNX_BLE_CHAR_STATUS_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"

// Provision write — Write / Write Without Response (JSON payload above)
#define LYNX_BLE_CHAR_PROVISION_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

// Device info snapshot — Read (serial, device_id, device_type, fw, hw)
#define LYNX_BLE_CHAR_INFO_UUID "6e400004-b5a3-f393-e0a9-e50e24dcca9e"

// Factory identity — Read + Write (serial write-once, qr_url, device_id)
#define LYNX_BLE_CHAR_FACTORY_UUID "6e400005-b5a3-f393-e0a9-e50e24dcca9e"
