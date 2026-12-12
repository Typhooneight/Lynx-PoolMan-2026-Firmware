# Lynx PoolMan 2026 — ESP32-S3 Firmware

Pool controller firmware for **ESP32-S3** (PlatformIO / Arduino).  
Talks to Ace Host at `https://www.typhooneight.com/lynx_led` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.  
`device_type`: **`lynx_poolman`**. Path cutover to `/lynxdevices` coordinates with the LED project.

**Provisioning:** Bluetooth LE GATT (SSID + password + `device_token` + `api_base`). SoftAP is out of MVP.

Pin map follows [Poolboy2026_hardware](https://github.com/Typhooneight/Poolboy2026_hardware) (`esp32s3-poolman-v1`). HTTPS/OTA/NVS patterns adapted from Lynx-LED-2026-Firmware.

---

## Board & pins (MVP)

| Net | GPIO | Role |
|-----|------|------|
| `SSR_MAIN` | 48 | Main pump dry contact (ASSR-1218) |
| `SSR_SOLAR` | 43 | Solar pump dry contact |
| `LIGHT_PWM` | 47 | 0–5 V pool light PWM |
| `OW_POOL` | 41 | OneWire pool temp |
| `OW_SOLAR` | 42 | OneWire solar return temp |
| `ADC_THERM` | 4 | Solar roof NTC |
| `DHT21_DATA` | 5 | Ambient |
| `USER_BTN` | 45 | Hold ≥4s clears Wi‑Fi NVS |
| `STAT_LED` | 46 | Status (active high) |

Out of MVP (defined, unused): Ethernet RMII, TFT/touch, HV board, voice, SoftAP, NRF24 (stub only).

**Confirm with Andrew** if PCB GPIO assignments change before fab.

---

## BLE GATT (iOS mirrors `include/ble_gatt_uuids.h`)

| Item | Value |
|------|--------|
| Advertised name | `Lynx-{last4 serial}` (`ble_name_prefix` = `Lynx-`) |
| Service | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Status (Read/Notify) | `6e400002-b5a3-f393-e0a9-e50e24dcca9e` |
| Provision (Write) | `6e400003-b5a3-f393-e0a9-e50e24dcca9e` |
| Info (Read) | `6e400004-b5a3-f393-e0a9-e50e24dcca9e` |

Provision write JSON:

```json
{
  "wifi_ssid": "home",
  "wifi_password": "…",
  "device_token": "…",
  "api_base": "https://www.typhooneight.com/lynx_led"
}
```

---

## MVP control surface

| Control | Cmd op | Notes |
|---------|--------|--------|
| Main pump Off/On/Auto | `set_pump` `{ "mode": "off\|on\|auto" }` | Auto ≈ always on until timer UI |
| Solar Off/On/Auto | `set_solar` `{ "mode": "…" }` | Auto uses roof vs pool ΔT |
| Pool light | `set_light` `{ "on": true, "level": 0..100 }` | |
| Name / location | `set_name` / `set_location` | Stored in NVS + state |
| Temps | (state only) | `temps.pool_c` / `solar_c` / `roof_c` / `ambient_c` |
| OTA | `ota_nudge` | GitHub Releases HTTPS + sha256 |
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

---

## OTA

```bash
./scripts/package-release.sh 0.1.0
# → dist/lynx-poolman-esp32s3-v0.1.0.bin + dist/manifest.json
```

Pushing a `v*` tag runs `.github/workflows/release-firmware.yml`.

---

## Layout

```
platformio.ini
include/   pins, config, ble_gatt_uuids, ble, nvs, wifi, http, ota, pool, …
src/       main + modules
scripts/   package-release.sh
.github/   release-firmware.yml
```

## Non-goals (MVP)

- SoftAP / Ethernet / HV switching board / voice / NRF24 protocol
- Full timer UI / cloud schedules
- MQTT broker client
- Committing Wi‑Fi passwords or device tokens
