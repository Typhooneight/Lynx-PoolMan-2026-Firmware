# Lynx PoolMan 2026 — ESP32-S3 Firmware

Pool controller firmware for **ESP32-S3** (PlatformIO / Arduino).  
Talks to Ace Host at `https://www.typhooneight.com/lynxdevices` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.  
`device_type`: **`lynx_poolman`**. Legacy `/lynx_led` is a 308 redirect on Ace Host.

**Provisioning:** Bluetooth LE GATT (SSID + password + `device_token` + `api_base`), and **SoftAP + captive portal** when Wi‑Fi credentials are missing or user-reset (BLE still works when creds are set that way).

Pin map follows Andrew’s **Pool Man 2026 Test Hardware** sheet (`Hardware connections.pdf` — ESP32-S3 WROOM Dev Kit). Differs from the Poolboy PCB map in [Poolboy2026_hardware](https://github.com/Typhooneight/Poolboy2026_hardware); production PCB may diverge again. HTTPS/OTA/NVS patterns adapted from Lynx-LED-2026-Firmware.

---

## Board & pins (MVP — test hardware)

| Net | GPIO | Role |
|-----|------|------|
| `SSR_MAIN` | 4 | Main filter pump |
| `SSR_SOLAR` | 5 | Solar pump |
| `LIGHT_PWM` | 6 | Light PWM |
| `DHT21_DATA` | 38 | Ambient DHT21 |
| `OW_POOL` | 47 | Dallas DS18B20 pool temp |
| `OW_SOLAR` | 48 | Dallas DS18B20 solar return |
| `ADC_THERM` | 7 | Solar roof thermistor (analog) |
| `I2C_SDA` / `I2C_SCL` | 17 / 15 | DS3231 RTC |
| `RTC_SQW` | 39 | RTC INT/SQW |
| `STAT_LED` | 21 | Wi‑Fi / SoftAP / Ace Host status LED (active HIGH) |
| `USER_BTN` | 44 | RXD0 / U0RXD — idle LOW; hold 3s SoftAP 5 min; hold 10s clear Wi‑Fi + SoftAP ≥5 min |

TFT/touch SPI (local UI): MISO 14, MOSI 11, SCLK 12, CS 10, DC 8, RST 9, TOUCH_CS 16, BL 13 (PWM).  
DS3231 RTC on I2C for the on-screen clock when present.

### Wi‑Fi status LED (GPIO 21)

| Status | LED |
|--------|-----|
| Not connected | OFF |
| Connecting to Wi‑Fi | FLASH 0.25 Hz (5% on, 95% off) |
| Wi‑Fi connected | FLASH 1 Hz (5% on, 95% off) |
| Connecting to Ace Host | FLASH 1 Hz (50% on, 50% off) |
| Connected to Ace Host | ON |
| SoftAP active | FLASH 5 Hz (10% on, 90% off) |

SoftAP-active overrides STA/server patterns while SoftAP portal LED is enabled (missing creds, failed join, or RXD0 3s hold). After a 10s credential wipe SoftAP stays up with the LED forced OFF.

**SoftAP:** SSID `PoolMan-{last4}` · captive portal at `http://192.168.4.1/` (scan / connect / Save / Exit). Active SoftAP clients keep SoftAP up past the 5‑minute dwell.

Out of MVP: Ethernet, HV board, voice, NRF24 (stub only), full timer UI.

---

## BLE GATT (iOS mirrors `include/ble_gatt_uuids.h`)

| Item | Value |
|------|--------|
| Advertised name | `Lynx-{last4 serial}` (`ble_name_prefix` = `Lynx-`) — BLE discovery only (iOS `BLEProvisionClient`) |
| Default display name | `Lynx PoolMan-{last4 serial}` (`LYNX_PRODUCT_LABEL`) — TFT / Ace Host / iOS; seeded on factory serial assign |
| SoftAP SSID | `PoolMan-{last4}` (`LYNX_PRODUCT_NAME`) |
| Service | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Status (Read/Notify) | `6e400002-b5a3-f393-e0a9-e50e24dcca9e` — includes `connection_status` |
| Provision (Write) | `6e400003-b5a3-f393-e0a9-e50e24dcca9e` — Wi‑Fi claim; also `op:release` |
| Info (Read) | `6e400004-b5a3-f393-e0a9-e50e24dcca9e` |
| Factory identity (Read/Write) | `6e400005-b5a3-f393-e0a9-e50e24dcca9e` — serial + `qr_payload` |

Provision write JSON (owner claim / Wi‑Fi):

```json
{
  "wifi_ssid": "home",
  "wifi_password": "…",
  "device_token": "…",
  "api_base": "https://www.typhooneight.com/lynxdevices"
}
```

Factory / release (pre-provision + Remove Device):

```json
{ "serial": "LYNX-XXXXA3F2", "qr_payload": "lynxdevices:claim:1:…", "device_id": "…" }
{ "op": "release", "qr_payload": "lynxdevices:claim:1:…" }
```

See `docs/factory-nvs-identity.md` and Project `docs/provisioning-qr-spec.md`.

---

## MVP control surface

| Control | Cmd op | Notes |
|---------|--------|--------|
| Main pump Off/On/Auto | `set_pump` `{ "mode": "off\|on\|auto" }` | Auto ≈ always on until timer UI |
| Solar Off/On/Auto | `set_solar` `{ "mode": "…" }` | Auto uses roof vs pool ΔT |
| Pool light | `set_light` `{ "on": true, "level": 0..100 }` | |
| Name / location | `set_name` / `set_location` | Stored in NVS + state |
| Remove Device | `release` / `release_ownership` | Clears token/owner/location; keeps serial+QR |
| Temps | (state only) | `temps.pool_c` / `solar_c` / `roof_c` / `ambient_c` |
| OTA | `ota_nudge` + auto-check | GitHub Releases HTTPS + sha256 |
| Ping | `ping` | |

---

## Flash from USB

```bash
pio run -e esp32-s3-poolman
pio run -e esp32-s3-poolman -t upload
pio device monitor -b 115200
```

Lab shortcut (skip BLE):

```bash
cp include/secrets.example.h include/secrets.h
# edit LYNX_DEV_* …
# uncomment -D LYNX_HAVE_SECRETS in platformio.ini
```

Register on Ace Host with `"device_type": "lynx_poolman"`, `hw_revision`: `esp32s3-poolman-v1`.

### Factory identity (serial / claim QR / touch cal)

Durable store: partition `nvs_fact` @ `0xFEC000` — separate from Wi‑Fi/token NVS. Serial is write-once. See [docs/factory-nvs-identity.md](docs/factory-nvs-identity.md).

After Admin register, write onto the device over **USB** (preferred) or **BLE Factory** char — not SoftAP:

```text
FACTORY_SET {"serial":"PMAN-F8B8","qr_url":"<claim.qr_url>","device_id":"<uuid>"}
```

---

## OTA

**Auto-check (device):** After a boot delay (~3 min) and then about every 6 hours while STA is up, the device GETs this product’s latest Release `manifest.json`:

`https://github.com/Typhooneight/Lynx-PoolMan-2026-Firmware/releases/latest/download/manifest.json`

It compares `version` to `LYNX_FIRMWARE_VERSION` (semver), and when newer + `min_hw` matches, downloads the `.bin` over HTTPS, verifies sha256, flashes the OTA slot, and reboots. Skips while SoftAP is active, Wi‑Fi is down, or BLE provision is joining. No GitHub token on device — **Releases must be public** (or Ace Host must later proxy a device-facing latest endpoint).

**Admin force:** Ace Host `ota_nudge` still works for pin/hold/force-target (may install any version, including rebuilds).

```bash
./scripts/package-release.sh 0.1.0
# → dist/lynx-poolman-esp32s3-v0.1.0.bin (OTA app @ 0x10000)
# → dist/bootloader.bin, partitions.bin, boot_app0.bin
# → dist/flash_parts.json  (Ace Host Admin Web Serial multi-part map)
# → dist/manifest.json
# → dist/*.factory.bin when esptool merge_bin is available
```

Pushing a `v*` tag runs `.github/workflows/release-firmware.yml`.

**USB flash:** Ace Host Admin Web Serial uses `flash_parts.json` (bootloader@0x0 + partitions@0x8000 + boot_app0@0xe000 + app@0x10000) with `flash_mode/freq/size: keep` so esptool-js does not rewrite the bootloader header (built images are DIO despite `board_build.flash_mode=qio`). Do **not** flash the OTA app `.bin` alone at `0x0`.

---

## Layout

```
platformio.ini
partitions/poolman_16MB.csv   # app0/app1 + nvs_fact
include/   pins, config, ble_gatt_uuids, factory_store, nvs, wifi, …
src/       main + modules
docs/      factory-nvs-identity.md
scripts/   package-release.sh
.github/   release-firmware.yml
```

## Local TFT UI

2.8″ 320×240 ILI9341 + XPT2046 resistive touch (`src/tft_ui.cpp`):

- Pump / solar Off·On·Auto (writes `pool_state`, persists NVS, posts Ace Host state when online)
- Light Off·On and level ±10%
- Temps read-only, Online/Offline + OTA status (`idle`/`waiting`/`checking`/`updating`/`current`/`error`) + fw version
- Name + location from NVS; clock from DS3231 when present

## Non-goals (MVP)

- Ethernet / HV switching board / voice / NRF24 protocol
- Full timer UI / cloud schedules
- MQTT broker client
- Committing Wi‑Fi passwords or device tokens
