# Factory NVS identity (serial / claim QR / touch cal)

PoolMan stores **core device identity** and **per-unit calibration** in a dedicated flash NVS partition that is **not** the runtime Wi‑Fi / token store.

| Item | Partition | Namespace | Notes |
|------|-----------|-----------|--------|
| Serial, provisioning QR payload, factory `device_id`, touch `calData[5]` | `nvs_fact` @ `0xFEC000` (16 KiB) | `factory` | Survives OTA + multi-part USB app flash |
| Wi‑Fi, device token, claim secret (runtime), last pump/solar/light, display name, owner_bound | default `nvs` @ `0x9000` | `lynx_pm` | Cleared by USER Wi‑Fi reset / factory-reset-keep-identity / **Remove Device** release; display name re-seeds to `Lynx PoolMan-{last4}` |

Partition table: `PoolMan/partitions.csv` (same map as `partitions/poolman_16MB.csv`; replaces stock `default_16MB.csv`). Main `nvs` / OTA / app offsets are unchanged; `spiffs` is shortened by 16 KiB to make room for `nvs_fact` before `coredump`.

## APIs (`lynx::factory`)

Headers live in `libraries/PoolManStore/src/factory_store.h`.


| API | Behavior |
|-----|----------|
| `getSerial` / `setSerialIfEmpty` | Serial is **write-once** after first valid assign |
| `getQrPayload` / `setQrPayload` | Opaque `lynxdevices:claim:1:…` (preferred); legacy https claim URLs accepted; updatable on reissue / release |
| `getQrUrl` / `setQrUrl` | Aliases of get/setQrPayload (transition) |
| **`getProvisioningQr` / `hasProvisioningQr`** | **TFT / UI read API** — payload string to encode in the on-device QR |
| **`loadProvisioningPayload`** | Bundles `serial` + `qrPayload` + `deviceId`; returns true when QR is set |
| `getDeviceId` / `setDeviceIdIfEmpty` | Ace Host UUID; write-once |
| `loadTouch` / `saveTouch` / `clearTouch` | Splash corner calibration |
| `migrateFromLegacyIfNeeded` | Copies serial/`device_id` from `lynx_pm`, touch from legacy `lynx_hw`, and `qr_url` → `qr_payload` |

### Ownership release (`lynx::nvs::clearOwnership`)

Used by Remove Device / Ace Host `POST /devices/{id}/release` handoff (BLE / USB / HTTPS cmd):

- Clears: device token, claim secret, `owner_bound`, location
- Reseeds display name to `Lynx PoolMan-{last4}`
- **Keeps:** factory serial, `device_id`, QR payload (optionally replaced with fresh `qr_payload` from release response)
- **Keeps:** Wi‑Fi credentials (re-claim can skip SSID entry)

### TFT provisioning QR button

```cpp
#include "factory_store.h"

String qr;
if (lynx::factory::getProvisioningQr(qr)) {
  // Encode `qr` as QR on TFT (opaque lynxdevices:claim:1:… payload).
}

lynx::factory::ProvisioningPayload p;
if (lynx::factory::loadProvisioningPayload(p)) {
  // p.qrPayload — text to encode; p.serial / p.deviceId for labels
}
```

`lynx::hw_cal` remains the TFT-facing façade for touch and delegates to `factory`.
`lynx::nvs::getSerial` / `setSerial` redirect to the factory store (set = write-once).

## Admin register → write onto device (USB / BLE, not SoftAP)

Ace Host `POST /api/admin/devices/register` returns (see Project `docs/provisioning-qr-spec.md`):

```json
{
  "device_id": "…",
  "serial": "LYNX-XXXXA3F2",
  "display_name": "Lynx PoolMan-A3F2",
  "claim": {
    "qr_payload": "lynxdevices:claim:1:<device_id>:<claim_secret>",
    "secret": "…"
  }
}
```

After firmware is on the board, write **serial + QR payload** into `nvs_fact` using **USB** (preferred after Admin Web Serial flash) or **BLE**. SoftAP is for Wi‑Fi setup only — not factory identity.

### USB CDC (Web Serial / PlatformIO monitor)

Line protocol (`\\n` terminated):

```
FACTORY_GET
FACTORY_SET {"serial":"LYNX-XXXXA3F2","qr_payload":"lynxdevices:claim:1:…","device_id":"…","name":"Lynx PoolMan-A3F2"}
```

Release ownership (keep serial+QR; optional fresh payload):

```
FACTORY_SET {"op":"release","qr_payload":"lynxdevices:claim:1:…"}
```

Responses: `FACTORY {…}`, `FACTORY_OK {…}`, or `FACTORY_ERR <reason>` (`serial_locked`, `bad_json`, …).

Then reboot (or wait for BLE advertising restart) so the advertised name becomes `Lynx PoolMan-` + last 4 of serial.

### BLE GATT (aligned with iOS `BLEProvisionClient` / `BLEGattUUIDs`)

| Char | UUID | Role |
|------|------|------|
| Service | `6e400001-…` | Provisioning |
| Status | `6e400002-…` | Read/Notify — includes `connection_status`, `owner_bound`, `has_qr` |
| Provision | `6e400003-…` | Write — Wi‑Fi + token; also `{ "op":"release", "qr_payload":"…" }` |
| Info | `6e400004-…` | Read — serial, name, `connection_status` |
| Factory | `6e400005-…` | Read/Write — serial write-once, `qr_payload`, device_id |

iOS `BLEProvisionClient` discovers service + provision/status/info for owner Wi‑Fi handoff. Factory is used by Admin pre-provision and Remove Device QR refresh.

### Connection status (LL-65)

Firmware derives wire values from SoftAP / STA / Ace Host HTTPS link (same logic as GPIO21 LED) and reports via:

- BLE status/info JSON field `connection_status`
- `POST /api/device/state` optional `connection_status`
- `POST /api/device/connection-status` on change

| Wire value | Meaning |
|------------|---------|
| `not_connected` | Not connected |
| `connecting_wifi` | Connecting to Wifi |
| `wifi_connected` | Wifi Connected |
| `connecting_server` | Connecting to Server |
| `connected_server` | Connected to Server |
| `softap_active` | SoftAP Active |

## Survival / erase

| Action | Runtime NVS | Factory `nvs_fact` |
|--------|-------------|--------------------|
| OTA `ota_nudge` / app slot swap | Kept | Kept |
| Admin USB multi-part (bootloader / partitions / boot_app0 / app) | Kept* | Kept |
| USER button Wi‑Fi clear | Wi‑Fi (+ optional token) cleared | Kept |
| `nvs::clearOwnership` / BLE-USB-cmd release | Token / owner / location cleared; name re-seeded | Serial + QR kept (QR may refresh) |
| `nvs::factoryResetKeepIdentity` | Cleared except defaults | Kept |
| Full chip erase / `esptool erase_flash` | Wiped | Wiped |

\*Partition table rewrite does not erase `0xFEC000` unless a tool explicitly erases that region. Avoid flashing a merged `.factory.bin` at `0x0` if you need to preserve factory data — prefer multi-part app-only updates after first provision.

## Names

| Surface | Format | Example |
|---------|--------|---------|
| BLE advertise | `Lynx PoolMan-{last4}` | `Lynx PoolMan-A3F2` |
| SoftAP SSID | `PoolMan-{last4}` | `PoolMan-A3F2` |
| Default display name | `Lynx PoolMan-{last4}` | `Lynx PoolMan-A3F2` |
