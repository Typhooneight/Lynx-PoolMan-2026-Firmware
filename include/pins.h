#pragma once
/**
 * Lynx PoolMan 2026 — ESP32-S3 pin map from Poolboy2026_hardware
 * (lynx-poolboy-circuit-design.md §3).
 *
 * MVP uses: SSR_MAIN, SSR_SOLAR, LIGHT_PWM, temp sensors, USER_BTN, STAT_LED.
 * Out of MVP (defined, unused): Ethernet RMII, TFT, touch, RTC SQW.
 * Confirm with Andrew before fab if any GPIO changes land on the PCB.
 */

#include <Arduino.h>

// ---- Outputs (MVP) ----
#ifndef LYNX_SSR_MAIN_PIN
#define LYNX_SSR_MAIN_PIN 48  // ASSR-1218 main pump dry contact
#endif
#ifndef LYNX_SSR_SOLAR_PIN
#define LYNX_SSR_SOLAR_PIN 43  // ASSR-1218 solar pump dry contact
#endif
#ifndef LYNX_LIGHT_PWM_PIN
#define LYNX_LIGHT_PWM_PIN 47  // LEDc → 0–5 V level shift (2-wire)
#endif

// ---- Sensors (MVP read-only) ----
#ifndef LYNX_OW_POOL_PIN
#define LYNX_OW_POOL_PIN 41  // OneWire pool water temp
#endif
#ifndef LYNX_OW_SOLAR_PIN
#define LYNX_OW_SOLAR_PIN 42  // OneWire solar return temp
#endif
#ifndef LYNX_ADC_THERM_PIN
#define LYNX_ADC_THERM_PIN 4  // Solar roof NTC divider (ADC1_CH3)
#endif
#ifndef LYNX_DHT21_PIN
#define LYNX_DHT21_PIN 5  // Ambient DHT21
#endif

// ---- User controls / status ----
#ifndef LYNX_USER_BUTTON_PIN
#define LYNX_USER_BUTTON_PIN 45  // SW3 active LOW; 10 kΩ PU
#endif
#ifndef LYNX_STATUS_LED_PIN
#define LYNX_STATUS_LED_PIN 46  // Active HIGH; 10 kΩ PD at boot
#endif
#ifndef LYNX_BOOT_BUTTON_PIN
#define LYNX_BOOT_BUTTON_PIN 0
#endif

// ---- I2C (touch + RTC; unused in MVP) ----
#ifndef LYNX_I2C_SDA
#define LYNX_I2C_SDA 8
#endif
#ifndef LYNX_I2C_SCL
#define LYNX_I2C_SCL 9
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

// ---- NRF24 (stubs only — not on Poolboy PCB; reserved for future) ----
#ifndef LYNX_NRF24_CE
#define LYNX_NRF24_CE (-1)
#endif
#ifndef LYNX_NRF24_CSN
#define LYNX_NRF24_CSN (-1)
#endif
#ifndef LYNX_NRF24_IRQ
#define LYNX_NRF24_IRQ (-1)
#endif
