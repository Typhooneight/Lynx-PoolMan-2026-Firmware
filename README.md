# Lynx PoolMan 2026 — ESP32-S3 Firmware (Arduino IDE)

Pool controller firmware for **ESP32-S3**, opened as an **Arduino IDE** sketch.  
Talks to Ace Host at `https://www.typhooneight.com/lynxdevices` using **MQTT-style HTTPS** (poll `cmd` / POST `state`) — **not** an MQTT broker.  
`device_type`: **`lynx_poolman`**. Default `LYNX_DEFAULT_API_BASE` is `/lynxdevices`; runtime still rewrites legacy `/lynx_led` NVS values.

**Provisioning:** Bluetooth LE GATT (SSID + password + `device_token` + `api_base`), and **SoftAP + captive portal** when Wi‑Fi credentials are missing or user-reset (BLE still works when creds are set that way).

Pin map follows Andrew’s **Pool Man 2026 Test Hardware** sheet (`Hardware connections.pdf` — ESP32-S3 WROOM Dev Kit). Differs from the Poolboy PCB map in [Poolboy2026_hardware](https://github.com/Typhooneight/Poolboy2026_hardware); production PCB may diverge again. HTTPS/OTA/NVS patterns adapted from Lynx-LED-2026-Firmware.

---

## Open in Arduino IDE

1. Install **Arduino IDE 2.x**.
2. Boards Manager: add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` and install **esp32 by Espressif Systems 2.0.17**.
3. Install libraries (vendored in this repo):

```bash
./scripts/install-arduino-libraries.sh
```

   Or set Arduino **Sketchbook location** to this repository root so `libraries/` is discovered automatically.

4. Open `PoolMan/PoolMan.ino`.
5. Tools menu (ESP32S3 Dev Module):
   - USB Mode: **Hardware CDC and JTAG**
   - USB CDC On Boot: **Enabled**
   - Flash Size: **16MB**
   - Flash Mode: **QIO 80MHz**
   - PSRAM: **OPI PSRAM**
   - Partition Scheme: **16M Flash (3MB APP/9.9MB FATFS)** — required so the IDE size check accepts this image. The sketch ships `PoolMan/partitions.csv` (dual OTA + `nvs_fact`); the ESP32 core copies that file over the menu scheme at build time.
   - Upload Speed: **921600**
6. Select the serial port and Upload.

CLI proof:

```bash
arduino-cli core install esp32:esp32@2.0.17 \
  --additional-urls https://espressif.github.io/arduino-esp32/package_esp32_index.json
./scripts/compile-arduino.sh
```

Host needs `pyserial` (`python3 -m pip install pyserial`) because the ESP32 core runs `esptool.py`.

Lab shortcut (skip BLE): copy `libraries/PoolManConfig/src/secrets.example.h` to `PoolMan/secrets.h`, edit `LYNX_DEV_*`, and add `-D LYNX_HAVE_SECRETS` to `PoolMan/build_opt.h`.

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
DS3231 RTC on I2C stores **UTC** (NTP sync when Wi‑Fi/Ace Host path is up). TFT clock shows **local** time from the NVS timezone (default `Australia/Sydney`, auto DST).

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

## BLE GATT (iOS mirrors `libraries/PoolManConfig/src/ble_gatt_uuids.h`)

| Item | Value |
|------|--------|
| Advertised name | `Lynx PoolMan-{last4 serial}` (`LYNX_PRODUCT_LABEL`) — BLE GAP discovery (iOS `BLEProvisionClient`) |
| Default display name | `Lynx PoolMan-{last4 serial}` (`LYNX_PRODUCT_LABEL`) — TFT / Ace Host / iOS; seeded on factory serial assign |
| SoftAP SSID | `PoolMan-{last4}` (`LYNX_PRODUCT_NAME`) |
| Service | `6e400001-b5a3-f393-e0a9-e50e24dcca9e` |
| Status (Read/Notify) | `6e400002-b5a3-f393-e0a9-e50e24dcca9e` — includes `connection_status` |
| Provision (Write w/ response) | `6e400003-b5a3-f393-e0a9-e50e24dcca9e` — Wi‑Fi claim; also `op`/`action:release` |
| Info (Read) | `6e400004-b5a3-f393-e0a9-e50e24dcca9e` |
| Factory identity (Read/Write) | `6e400005-b5a3-f393-e0a9-e50e24dcca9e` — serial + `qr_payload` |

Provision path notes (v0.1.15+): SoftAP is deferred ~45s when Wi‑Fi creds are missing so BLE GAP can advertise; SoftAP pauses (gentle, no Wi‑Fi radio reset) while BLE needs the radio; ADV puts the service UUID in the primary packet and `Lynx PoolMan-{last4}` in the scan response; ATT MTU 517; provision char is write-with-response only.

---

## MVP control surface

| Control | Cmd op | Notes |
|---------|--------|--------|
| Main pump Off/On/Auto | `set_pump` `{ "mode": "off\|on\|auto" }` | Auto ≈ always on until timer UI |
| Solar Off/On/Auto | `set_solar` `{ "mode": "…" }` | Auto uses roof vs pool ΔT |
| Pool light | `set_light` `{ "on": true, "level": 0..100 }` | |
| Name / location | `set_name` / `set_location` | Stored in NVS + state |
| Timezone | `set_timezone` `{ "timezone": "Australia/Sydney" }` | NVS + local clock / DST; also BLE `timezone` |
| Remove Device | `release` / `release_ownership` | Clears token/owner/location; keeps serial+QR |
| Temps | (state only) | `temps.pool_c` / `solar_c` / `roof_c` / `ambient_c` |
| OTA | `ota_nudge` | GitHub Releases HTTPS + sha256 |
| Ping | `ping` | |

---

## FreeRTOS tasks

| Task | Core | Owns |
|------|------|------|
| `pm_control` | 1 | Temperature sample, pump/solar/light Auto, SSR/PWM |
| `pm_ui` | 1 | ILI9341 + XPT2046 (SPI). Touch writes pool state; Ace Host POST is requested, not performed here |
| `pm_net` | 0 | STA/SoftAP/captive portal, GPIO21 LED, RXD0 button, NTP, Ace Host HTTPS, heartbeat, OTA |
| `pm_ble` | 0 | NimBLE loop, deferred reboot after provision |
| `pm_io` | 1 | USB CDC + UART0 `FACTORY_GET` / `FACTORY_SET` |

Shared modules take a recursive mutex (`PoolManSync`). HTTPS/OTA drop that mutex for the transfer so the TFT and pumps stay live.

---

## Factory identity (serial / claim QR / touch cal)

Durable store: partition `nvs_fact` @ `0xFEC000` — separate from Wi‑Fi/token NVS. Serial is write-once. See [docs/factory-nvs-identity.md](docs/factory-nvs-identity.md).

After Admin register, write onto the device over **USB** (preferred) or **BLE Factory** char — not SoftAP:

```text
FACTORY_SET {"serial":"PMAN-F8B8","qr_url":"<claim.qr_url>","device_id":"<uuid>"}
```

Factory console listens on **UART0 (CP210x)** and USB CDC.

---

## Flash / OTA

USB flash is still multi-part: bootloader @ `0x0`, partitions @ `0x8000`, `boot_app0` @ `0xe000`, app @ `0x10000`. Do **not** flash the OTA app `.bin` alone at `0x0`.

```bash
./scripts/package-release.sh 0.1.21
```

Never flash a merged factory image if `nvs_fact` identity must be preserved.

---

## Layout

```
PoolMan/PoolMan.ino          Arduino sketch
PoolMan/partitions.csv       dual OTA + nvs_fact
PoolMan/build_opt.h          firmware version / USB CDC flags
PoolMan/sketch.yaml          pinned core + library dirs
libraries/PoolMan*           custom firmware libraries
libraries/<third-party>      vendored versions (see libraries/VERSIONS.md)
docs/factory-nvs-identity.md
scripts/compile-arduino.sh
scripts/install-arduino-libraries.sh
scripts/package-release.sh
```

## Local TFT UI

2.8″ 320×240 ILI9341 + XPT2046 resistive touch:

- Pump / solar Off·On·Auto (writes `pool_state`, persists NVS, posts Ace Host state when online)
- Light Off·On and level ±10%
- Temps read-only, Online/Offline + fw version (OTA idle until `ota_nudge`)
- Name + location from NVS; local clock from DS3231 UTC + timezone (NTP when online)
- Bottom-right **QR** opens the factory claim QR overlay

## Non-goals (MVP)

- Ethernet / HV switching board / voice / NRF24 protocol
- Full timer UI / cloud schedules
- MQTT broker client
- Committing Wi‑Fi passwords or device tokens
