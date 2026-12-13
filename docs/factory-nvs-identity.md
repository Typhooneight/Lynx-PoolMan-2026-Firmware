# Factory NVS identity (serial / claim QR / touch cal)

PoolMan stores **core device identity** and **per-unit calibration** in a dedicated flash NVS partition that is **not** the runtime Wi‑Fi / token store.

| Item | Partition | Namespace | Notes |
|------|-----------|-----------|--------|
| Serial, claim QR URL, factory `device_id`, touch `calData[5]` | `nvs_fact` @ `0xFEC000` (16 KiB) | `factory` | Survives OTA + multi-part USB app flash |
| Wi‑Fi, device token, claim secret (runtime), last pump/solar/light, display name | default `nvs` @ `0x9000` | `lynx_pm` | Cleared by USER Wi‑Fi reset / factory-reset-keep-identity; display name re-seeds to `PoolMan-{last4}` from factory serial when empty |

Partition table: `partitions/poolman_16MB.csv` (replaces stock `default_16MB.csv`). Main `nvs` / OTA / app offsets are unchanged; `spiffs` is shortened by 16 KiB to make room for `nvs_fact` before `coredump`.

## APIs (`lynx::factory`)

| API | Behavior |
|-----|----------|
| `getSerial` / `setSerialIfEmpty` | Serial is **write-once** after first valid assign |
| `getQrUrl` / `setQrUrl` | Low-level claim URL storage; updatable on claim re-issue |
| **`getProvisioningQr` / `hasProvisioningQr`** | **TFT / UI read API** — claim URL string to encode in the on-device QR |
| **`loadProvisioningPayload`** | Bundles `serial` + `qrUrl` + `deviceId`; returns true when QR is set |
| `getDeviceId` / `setDeviceIdIfEmpty` | Ace Host UUID; write-once |
| `loadTouch` / `saveTouch` / `clearTouch` | Splash corner calibration |
| `migrateFromLegacyIfNeeded` | Copies serial/`device_id` from `lynx_pm` and touch from legacy `lynx_hw` once |

### TFT provisioning QR button (PP-18)

```cpp
#include "factory_store.h"

String qr;
if (lynx::factory::getProvisioningQr(qr)) {
  // Encode `qr` as QR on TFT (Ace Host claim URL).
}

// Or:
lynx::factory::ProvisioningPayload p;
if (lynx::factory::loadProvisioningPayload(p)) {
  // p.qrUrl — payload to encode; p.serial / p.deviceId for labels
}
```

`lynx::hw_cal` remains the TFT-facing façade for touch and delegates to `factory`.
`lynx::nvs::getSerial` / `setSerial` redirect to the factory store (set = write-once).

## Admin register → write onto device (USB / BLE, not SoftAP)

Ace Host `POST /api/admin/devices/register` returns:

```json
{
  "device_id": "…",
  "serial": "PMAN-F8B8",
  "claim": { "qr_url": "https://…/claim?d=…&c=…&v=1", "secret": "…" }
}
```

After firmware is on the board, write **serial + QR** into `nvs_fact` using **USB** (preferred after Admin Web Serial flash) or **BLE** (cable-free). SoftAP is for Wi‑Fi setup only — not factory identity.

### USB CDC (Web Serial / PlatformIO monitor)

Line protocol (`\\n` terminated):

```
FACTORY_GET
FACTORY_SET {"serial":"PMAN-F8B8","qr_url":"https://www.typhooneight.com/lynx_led/claim?d=…&c=…&v=1","device_id":"…"}
```

Responses: `FACTORY {…}`, `FACTORY_OK {…}`, or `FACTORY_ERR <reason>` (`serial_locked`, `bad_json`, …).

Example after register (Chrome console while the Admin flash port is open, or any serial tool at 115200):

```text
FACTORY_SET {"serial":"PMAN-F8B8","qr_url":"<claim.qr_url>","device_id":"<device_id>"}
```

Then reboot (or wait for BLE advertising restart) so the advertised name becomes `Lynx-` + last 4 of serial.

### BLE GATT

Characteristic UUID `6e400005-b5a3-f393-e0a9-e50e24dcca9e` (Read + Write) on the existing PoolMan service.

Write UTF-8 JSON (same fields as USB). Read returns the factory snapshot JSON.

This is separate from the Wi‑Fi **Provision** characteristic (`…003`), which still requires `wifi_ssid` for owner claim/handoff.

### What Ace Host Admin should do (follow-up)

1. Flash multi-part firmware (unchanged).
2. Call `POST /api/admin/devices/register` with `device_type: lynx_poolman`.
3. **New:** while USB Serial is still connected (or via Web Bluetooth), send `FACTORY_SET` with `serial`, `claim.qr_url`, and `device_id`.
4. Show the claim QR to the owner as today.

Firmware ships the device-side contract in this release. Ace Host SPA wiring (post-register USB write on `/admin/flash`) is a **separate App change**.

## Survival / erase

| Action | Runtime NVS | Factory `nvs_fact` |
|--------|-------------|--------------------|
| OTA `ota_nudge` / app slot swap | Kept | Kept |
| Admin USB multi-part (bootloader / partitions / boot_app0 / app) | Kept* | Kept |
| USER button Wi‑Fi clear | Wi‑Fi (+ optional token) cleared | Kept |
| `nvs::factoryResetKeepIdentity` | Cleared except defaults; serial no longer stored there | Kept |
| Full chip erase / `esptool erase_flash` | Wiped | Wiped |

\*Partition table rewrite does not erase `0xFEC000` unless a tool explicitly erases that region. Avoid flashing a merged `.factory.bin` at `0x0` if you need to preserve factory data — prefer multi-part app-only updates after first provision.

## BLE advertised name

`Lynx-{last4 of factory serial}` when serial is set; otherwise falls back to factory/`lynx_pm` `device_id` hex tail, then eFuse MAC (unchanged).
