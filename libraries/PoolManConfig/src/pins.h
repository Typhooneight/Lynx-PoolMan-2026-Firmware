#pragma once
/**
 * Lynx PoolMan 2026 — ESP32-S3 pin map.
 *
 * Source of truth for **test hardware**: Andrew’s “Hardware connections.pdf”
 * (Pool Man 2026 Test Hardware — ESP32-S3 WROOM Dev Kit).
 *
 * Differs from Poolboy2026_hardware PCB (lynx-poolboy-circuit-design.md §3);
 * production PCB may re-align later — keep this file as the wired Dev Kit map.
 *
 * MVP uses: SSR_MAIN, SSR_SOLAR, LIGHT_PWM, temp sensors, USER_BTN (RXD0),
 * STAT_LED (GPIO21 Wi‑Fi status). TFT / touch / RTC driven by tft_ui + rtc_clock.
 */

#include <Arduino.h>

// ---- Outputs (MVP) — Andrew test hardware ----
#ifndef LYNX_SSR_MAIN_PIN
#define LYNX_SSR_MAIN_PIN 4  // Main filter pump
#endif
#ifndef LYNX_SSR_SOLAR_PIN
#define LYNX_SSR_SOLAR_PIN 5  // Solar pump
#endif
#ifndef LYNX_LIGHT_PWM_PIN
#define LYNX_LIGHT_PWM_PIN 6  // Light PWM output
#endif

// ---- Sensors (MVP read-only) ----
#ifndef LYNX_DHT21_PIN
#define LYNX_DHT21_PIN 38  // DHT21 (OneWire-style single-wire bus per Andrew)
#endif
#ifndef LYNX_OW_POOL_PIN
#define LYNX_OW_POOL_PIN 47  // Dallas DS18B20 pool temperature
#endif
#ifndef LYNX_OW_SOLAR_PIN
#define LYNX_OW_SOLAR_PIN 48  // Dallas DS18B20 solar return temperature
#endif
#ifndef LYNX_ADC_THERM_PIN
#define LYNX_ADC_THERM_PIN 7  // Solar roof thermistor (analog)
#endif

// ---- User controls / status ----
// Wi‑Fi status LED on GPIO 21 (Andrew SoftAP policy, 2026-12-13).
#ifndef LYNX_STATUS_LED_PIN
#define LYNX_STATUS_LED_PIN 21  // Active HIGH Wi‑Fi status LED
#endif
// Momentary SoftAP / Wi‑Fi-reset button on ESP32-S3 RXD0 (U0RXD = GPIO44).
// Idle pulled LOW (INPUT_PULLDOWN); press drives HIGH.
#ifndef LYNX_USER_BUTTON_PIN
#define LYNX_USER_BUTTON_PIN 44  // RXD0 / U0RXD — hold 3s SoftAP, 10s clear Wi‑Fi
#endif
#ifndef LYNX_BOOT_BUTTON_PIN
#define LYNX_BOOT_BUTTON_PIN 0
#endif

// ---- I2C — DS3231 RTC (Andrew) ----
#ifndef LYNX_I2C_SDA
#define LYNX_I2C_SDA 17
#endif
#ifndef LYNX_I2C_SCL
#define LYNX_I2C_SCL 15
#endif
#ifndef LYNX_RTC_SQW_PIN
#define LYNX_RTC_SQW_PIN 39  // RTC_INT_SQW
#endif

// ---- TFT + resistive touch (SPI) — 2.8" ILI9341 + XPT2046 ----
#ifndef LYNX_TFT_MISO
#define LYNX_TFT_MISO 14
#endif
#ifndef LYNX_TFT_MOSI
#define LYNX_TFT_MOSI 11
#endif
#ifndef LYNX_TFT_SCLK
#define LYNX_TFT_SCLK 12
#endif
#ifndef LYNX_TFT_CS
#define LYNX_TFT_CS 10
#endif
#ifndef LYNX_TFT_DC
#define LYNX_TFT_DC 8
#endif
#ifndef LYNX_TFT_RST
#define LYNX_TFT_RST 9
#endif
#ifndef LYNX_TOUCH_CS
#define LYNX_TOUCH_CS 16
#endif
#ifndef LYNX_TFT_BL
#define LYNX_TFT_BL 13  // PWM LCD backlight
#endif

// ---- Light PWM (LEDc) ----
#ifndef LYNX_LIGHT_LEDC_CHANNEL
#define LYNX_LIGHT_LEDC_CHANNEL 0
#endif
#ifndef LYNX_LIGHT_LEDC_FREQ_HZ
#define LYNX_LIGHT_LEDC_FREQ_HZ 5000
#endif
#ifndef LYNX_LIGHT_LEDC_RES_BITS
#define LYNX_LIGHT_LEDC_RES_BITS 10  // 0..1023
#endif

// ---- NRF24 (stubs only) ----
#ifndef LYNX_NRF24_CE
#define LYNX_NRF24_CE (-1)
#endif
#ifndef LYNX_NRF24_CSN
#define LYNX_NRF24_CSN (-1)
#endif
#ifndef LYNX_NRF24_IRQ
#define LYNX_NRF24_IRQ (-1)
#endif
