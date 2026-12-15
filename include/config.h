// Board pinout and tunables. Change pins here only.
//
// Pin map = the bench wiring verified on 15 Dec 2026: GPS on UART2 (GPIO16/17),
// MQ-135 on GPIO34, I2C character LCD on 21/22 (powered from VIN, 5 V). The
// PMS5003 is optional and sits on UART1 (GPIO26/25); with nothing connected there the PM values are sent as
// null. Board: classic ESP32-WROOM-32 DevKit ("ESP32 Dev Module"), not WROVER
// and not C3/C6/S3 (the Bluetooth link needs the classic ESP32's BLE radio,
// and the pins differ on the others). No temperature/humidity sensor.
#pragma once

#include <stdint.h>

// Wi-Fi credentials and ingest URL live in secrets.h (git-ignored).
// Copy include/secrets.example.h to include/secrets.h and fill it in.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

// Wi-Fi uploads are compiled in only when secrets.h exists. Without it the
// node sends over Bluetooth and USB only, and the firmware is small enough for
// the default "Default 4MB with spiffs" partition scheme. With Wi-Fi AND
// Bluetooth the image is ~1.35 MB: pick "Minimal SPIFFS" in the Arduino IDE
// (PlatformIO does this in platformio.ini).
#ifndef AQ_ENABLE_WIFI
#if __has_include("secrets.h")
#define AQ_ENABLE_WIFI 1
#else
#define AQ_ENABLE_WIFI 0
#endif
#endif

// ----- Identity --------------------------------------------------------------
#ifndef AQ_DEVICE_ID
#define AQ_DEVICE_ID "ece_aqi_node_01"
#endif

// ----- NEO-6M GPS on UART2 (9600 NMEA), verified on the bench ---------------
#define PIN_GPS_RX 16  // ESP32 RX2 <- GPS TX
#define PIN_GPS_TX 17  // ESP32 TX2 -> GPS RX (optional; firmware never sends)
#define GPS_BAUD 9600

// ----- PMS5003 on UART1 (9600 8N1), optional --------------------------------
// UART1's default pins are the flash chip, so it is always remapped here.
#define PIN_PMS_RX 26  // ESP32 RX1 <- PMS5003 TX
#define PIN_PMS_TX 25  // ESP32 TX1 -> PMS5003 RX
#define PMS_BAUD 9600

// ----- MQ-135 analog via 10k / 10k divider on ADC1 --------------------------
#define PIN_MQ135_ADC 34  // ADC1_CH6 (ADC2 can't be used while Wi-Fi is on)
// Measure the real 5 V rail once with a multimeter; boost modules often give
// 5.1-5.2 V.
#define MQ135_SUPPLY_V 5.0f
#define MQ135_DIVIDER_TOP_KOHM 10.0f
#define MQ135_DIVIDER_BOTTOM_KOHM 10.0f
// Load resistor on the MQ-135 breakout. Read the SMD resistor next to the
// sensor: "102" = 1 kOhm, "103" = 10 kOhm. Many FC-22 style modules use 1k.
// The firmware accounts for the divider sitting in parallel with it.
#define MQ135_LOAD_KOHM 1.0f
// Clean-air baseline. Replace after the Phase 3 burn-in by typing `cal` in the
// serial monitor outdoors in clean air; the value is saved to flash (NVS).
#define MQ135_DEFAULT_R0_KOHM 76.63f
#define MQ135_AMBIENT_PPM 420.0f   // background CO2 used for `cal`
#define MQ135_WARMUP_MS 120000UL   // dossier: 60-120 s heater warm-up
#define MQ135_ADC_OVERSAMPLE 16

// ----- I2C character LCD (HD44780 + PCF8574 backpack) -----------------------
// Replaced the 0.96" SSD1306 OLED (0x3C). Power the LCD from VIN (5 V): on 3V3
// the backlight lights but no characters show. Set contrast with the blue
// potentiometer on the backpack.
#define PIN_I2C_SDA 21
#define PIN_I2C_SCL 22
#define I2C_FREQ_HZ 100000         // the PCF8574 is rated for 100 kHz
#define LCD_I2C_ADDR 0x27          // PCF8574T backpack (most common)
#define LCD_I2C_ADDR_ALT 0x3F      // PCF8574AT backpack; tried if 0x27 is silent
#define LCD_COLS 16                // 16x2 module; use 20 and 4 for a 20x4
#define LCD_ROWS 2
#define LCD_PAGE_MS 3000UL         // 2-row screens alternate readings / status

// ----- Bluetooth (BLE) link to the laptop -------------------------------------
// Name shown in Chrome's Bluetooth chooser. Keep it under 29 characters.
#ifndef BLE_DEVICE_NAME
#define BLE_DEVICE_NAME "AirTrace-32"
#endif
#define BLE_TX_POWER_DBM 9    // max on ESP32; lower it to save battery
#define BLE_PREFERRED_MTU 247 // asks the laptop for big packets; 23 still works

// ----- Timing (all non-blocking, see lib/aq_core/src/scheduler.h) -----------
#define FILTER_WINDOW 10                 // dossier: 10-sample moving average
#define MQ135_SAMPLE_INTERVAL_MS 1000UL
#define DISPLAY_INTERVAL_MS 1000UL
#define PUBLISH_INTERVAL_MS 10000UL      // one telemetry packet every 10 s
#define UPLINK_INTERVAL_MS 1000UL        // send at most one queued packet per tick
#define WIFI_RETRY_INTERVAL_MS 15000UL
#define HTTP_TIMEOUT_MS 2500
#define GPS_FIX_MAX_AGE_MS 5000UL
// UART RX buffers sized so a slow HTTP POST can't overflow them (9600 baud is
// ~960 bytes/s).
#define UART_RX_BUFFER_BYTES 4096

// ----- Offline buffer --------------------------------------------------------
// 90 packets x 384 B = ~34 KB of RAM, i.e. 15 minutes of data at one packet
// per 10 s. Older packets are overwritten first if Wi-Fi stays down longer.
#define OFFLINE_BUFFER_PACKETS 90
#define PACKET_SLOT_BYTES 384
