// Board pinout and tunables. Change pins here only.
//
// Pin map = corrected wiring plan v2 (project file wiring/wiring-v2.md), which
// replaces the dossier's section 4 table: GPS moved off strapping pin GPIO2,
// MQ-135 divider changed to 10k/10k. Board: ESP32-WROOM-32 DevKit (not WROVER,
// not C6/S3). To go back to the dossier wiring: GPS RX 4 / TX 2, divider
// bottom 20k.
#pragma once

#include <stdint.h>

// Wi-Fi credentials and ingest URL live in secrets.h (git-ignored).
// Copy include/secrets.example.h to include/secrets.h and fill it in.
#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.example.h"
#endif

// ----- Identity --------------------------------------------------------------
#ifndef AQ_DEVICE_ID
#define AQ_DEVICE_ID "ece_aqi_node_01"
#endif

// ----- PMS5003 on UART2 (9600 8N1) -----------------------------------------
#define PIN_PMS_RX 16  // ESP32 RX2 <- PMS5003 TX
#define PIN_PMS_TX 17  // ESP32 TX2 -> PMS5003 RX
#define PMS_BAUD 9600

// ----- NEO-6M GPS on UART1 (9600 NMEA) -------------------------------------
// UART1's default pins are the flash chip, so it is always remapped here.
#define PIN_GPS_RX 26  // ESP32 RX1 <- GPS TX
#define PIN_GPS_TX 25  // ESP32 TX1 -> GPS RX (optional; firmware never sends)
#define GPS_BAUD 9600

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

// ----- DHT22 (optional) -----------------------------------------------------
// Set to 1 only if a DHT22 is wired to PIN_DHT. With 0 (the default) the node
// runs without it: temp_c and humidity_pct are sent as null, the OLED shows
// "--", and MQ-135 compensation uses fixed defaults of 20 C / 33 % RH (the
// datasheet reference point, correction factor ~1.0). Can also be set from
// platformio.ini with build_flags = -DAQ_HAS_DHT22=1.
#ifndef AQ_HAS_DHT22
#define AQ_HAS_DHT22 0
#endif
#define PIN_DHT 27

// ----- SSD1306 OLED, I2C 400 kHz --------------------------------------------
#define PIN_I2C_SDA 21
#define PIN_I2C_SCL 22
#define I2C_FREQ_HZ 400000
#define OLED_I2C_ADDR 0x3C
#define OLED_WIDTH 128
#define OLED_HEIGHT 64

// ----- Timing (all non-blocking, see lib/aq_core/src/scheduler.h) -----------
#define FILTER_WINDOW 10                 // dossier: 10-sample moving average
#define MQ135_SAMPLE_INTERVAL_MS 1000UL
#define DHT_INTERVAL_MS 2500UL           // DHT22 needs >= 2 s between reads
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
