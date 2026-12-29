#pragma once
/**
 * Lynx PoolMan BLE GATT UUIDs — shared constants for firmware + iOS
 * `BLEProvisionClient` / `BLEGattUUIDs`.
 *
 * Advertised GAP name: Lynx PoolMan-{last4 of serial} (LYNX_PRODUCT_LABEL).
 * Same format as default display name (NVS / Ace Host / iOS BLEProvisionClient).
 *
 * Provision write payload (UTF-8 JSON) — owner claim / Wi‑Fi handoff:
 *   {
 *     "wifi_ssid": "...",
 *     "wifi_password": "...",
 *     "device_token": "...",
 *     "api_base": "https://www.typhooneight.com/lynxdevices",  // optional
 *     "device_id": "...",       // optional
 *     "device_type": "lynx_poolman",  // optional (iOS BLEProvisionPayload)
 *     "serial": "...",          // optional; write-once when factory empty
 *     "name": "...",            // optional
 *     "location": "...",        // optional
 *     "timezone": "Australia/Sydney"  // optional IANA or POSIX TZ
 *   }
 *
 * Provision characteristic is WRITE (with response) only so CoreBluetooth uses
 * reliable long writes for ~300–500+ byte JSON (WRITE_NR cannot fragment).
 * Peripheral requests MTU 517. SoftAP is paused while a BLE central is connected.
 *
 * Provision / Factory release (Remove Device) — clears owner while keeping
 * serial + QR (pre_provisioned). Optional fresh claim QR from Ace Host release:
 *   { "op": "release", "qr_payload": "lynxdevices:claim:1:<device_id>:<secret>" }
 * Aliases for op: "release_ownership", "clear_owner".
 * Also accepts iOS legacy field `"action": "release"` as an alias for `op`.
 *
 * Prefer Factory characteristic for serial/QR (write-once identity); Provision
 * serial is accepted only when factory serial is still empty.
 *
 * Factory characteristic (read/write) UTF-8 JSON — Admin pre-provisioning:
 *   Write: {
 *     "serial":"…",
 *     "qr_payload":"lynxdevices:claim:1:…",
 *     "device_id":"…",
 *     "name":"…"                 // optional display name
 *   }
 *   Also accepts nested claim.qr_payload / legacy qr_url / claim.qr_url.
 *   Read:  {
 *     "serial":"…", "qr_payload":"…", "device_id":"…",
 *     "has_cal":bool, "fw":"…", "name":"…"
 *   }
 *
 * SoftAP captive portal is also available when Wi‑Fi creds are missing/reset.
 *
 * Status characteristic (read/notify) UTF-8 JSON:
 *   {
 *     "v": 1,
 *     "serial": "...",
 *     "device_id": "...",
 *     "device_type": "lynx_poolman",
 *     "fw": "0.1.16",
 *     "has_wifi": true|false,
 *     "wifi_connected": true|false,
 *     "has_token": true|false,
 *     "owner_bound": true|false,
 *     "has_qr": true|false,
 *     "connection_status": "not_connected|connecting_wifi|wifi_connected|connecting_server|connected_server|softap_active",
 *     "provisioning": "idle|ready|joining|done|error"
 *   }
 *
 * iOS CoreBluetooth: mirror these UUID strings exactly (case-insensitive).
 * BLEProvisionClient discovers service + provision/status/info; factory is used
 * by Admin / Remove Device refresh paths.
 */

// Lynx PoolMan Provisioning service
#define LYNX_BLE_SERVICE_UUID "6e400001-b5a3-f393-e0a9-e50e24dcca9e"

// Status — Read + Notify
#define LYNX_BLE_CHAR_STATUS_UUID "6e400002-b5a3-f393-e0a9-e50e24dcca9e"

// Provision write — Write with response only (JSON payload above; long writes)
#define LYNX_BLE_CHAR_PROVISION_UUID "6e400003-b5a3-f393-e0a9-e50e24dcca9e"

// Device info snapshot — Read (serial, device_id, device_type, fw, hw)
#define LYNX_BLE_CHAR_INFO_UUID "6e400004-b5a3-f393-e0a9-e50e24dcca9e"

// Factory identity — Read + Write (serial write-once, qr_payload, device_id)
#define LYNX_BLE_CHAR_FACTORY_UUID "6e400005-b5a3-f393-e0a9-e50e24dcca9e"
