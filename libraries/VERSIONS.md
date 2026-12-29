# Vendored Arduino libraries

Exact versions copied into `libraries/` so the sketch builds without Library Manager.
DallasTemperature 3.11.0 has no git tag; the vendored tree is commit `cf58845` (`library.properties` version 3.11.0), matching PlatformIO `milesburton/DallasTemperature@^3.11.0`.
XPT2046_Touchscreen is commit `f956c5d` (library version 1.4), matching the previous PlatformIO pin.

| Library | Version | Source |
| --- | --- | --- |
| ArduinoJson | 7.2.1 | bblanchon/ArduinoJson tag v7.2.1 |
| NimBLE-Arduino | 1.4.3 | h2zero/NimBLE-Arduino tag 1.4.3 |
| OneWire | 2.3.8 | PaulStoffregen/OneWire tag v2.3.8 |
| DallasTemperature | 3.11.0 | milesburton commit cf58845 |
| DHT sensor library | 1.4.6 | adafruit/DHT-sensor-library tag 1.4.6 |
| Adafruit Unified Sensor | 1.1.14 | adafruit/Adafruit_Sensor tag 1.1.14 |
| Adafruit ILI9341 | 1.6.1 | adafruit/Adafruit_ILI9341 tag 1.6.1 |
| Adafruit GFX Library | 1.11.11 | adafruit/Adafruit-GFX-Library tag 1.11.11 |
| Adafruit BusIO | 1.16.2 | adafruit/Adafruit_BusIO tag 1.16.2 |
| XPT2046_Touchscreen | 1.4 | PaulStoffregen commit f956c5d |
| RTClib | 2.1.4 | adafruit/RTClib tag 2.1.4 |
| QRCode | 0.0.1 | ricmoo/QRCode |

ESP32 Arduino core: **esp32:esp32 2.0.17** (same generation as PlatformIO espressif32 6.9.0).

`qrcode.h` from ricmoo collides with the ESP32 core SDK header of the same name. PoolManUi compiles its own copy under `PoolManUi/src/ricmoo/`.
