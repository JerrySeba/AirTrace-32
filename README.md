# AirTrace 32

Firmware for a portable ESP32 air quality node that measures PM1.0, PM2.5 and PM10 (PMS5003), a gas index (MQ-135), optionally temperature and humidity (DHT22, off by default), and geo-tags every reading with GPS (NEO-6M). Readings show on a 0.96" OLED and are sent as JSON to a dashboard for street-level pollution heatmaps of Bengaluru hotspots.

This is **Phase 1 (firmware scaffolding)** of the project roadmap. The dashboard (Phase 2) consumes the JSON described below.

## Quick start

1. Install [PlatformIO](https://platformio.org/install) (VS Code extension or `pip install platformio`).
2. Optional, for uploads: `cp include/secrets.example.h include/secrets.h` and fill in your Wi-Fi and ingest URL. Without it the node runs in serial-only mode.
3. Build and flash: `pio run -e esp32dev -t upload`
4. Watch the output: `pio device monitor` (115200 baud). A JSON packet prints every 10 s.
5. Run the unit tests on your PC (no board needed): `pio test -e native`

## Wiring (ESP32-WROOM-32 DevKit)

This follows the corrected wiring plan v2, which replaces the pin table in section 4 of the project dossier. It moves the GPS off GPIO2 (a boot strapping pin) and changes the MQ-135 divider to 10k/10k so the ADC stays in its accurate range.

| Part | Signal | ESP32 pin | Power |
|---|---|---|---|
| PMS5003 | TX → RX2 / RX ← TX2 | GPIO16 / GPIO17 | 5 V |
| NEO-6M GPS | TX → RX1 / RX ← TX1 | GPIO26 / GPIO25 | 5 V (breakout has its own regulator) |
| MQ-135 | AO → 10 kΩ → GPIO34, GPIO34 → 10 kΩ → GND | GPIO34 (ADC1) | 5 V |
| DHT22 *(optional, not fitted by default)* | DATA | GPIO27 | 3.3 V |
| SSD1306 OLED | SDA / SCL | GPIO21 / GPIO22 | 3.3 V |

All pins and the divider values are set in [`include/config.h`](include/config.h). Before the first real readings:

- **MQ-135 load resistor:** read the small SMD resistor next to the sensor on your module. `102` = 1 kΩ, `103` = 10 kΩ. Set `MQ135_LOAD_KOHM` to match. The firmware already accounts for the divider sitting in parallel with it.
- **5 V rail:** measure it once with a multimeter and put the value in `MQ135_SUPPLY_V`. Boost modules often give 5.1 to 5.2 V.
- Use a WROOM board, not WROVER (GPIO16/17 are taken by PSRAM there). ESP32-C6 and S3 boards need a different pin map.

## Telemetry JSON

Matches the schema in the project dossier (section 5), posted with `Content-Type: application/json` to `INGEST_URL`:

```json
{
  "device_id": "ece_aqi_node_01",
  "timestamp_utc": "2026-12-12T07:15:00Z",
  "location": { "lat": 12.917700, "lng": 77.623800, "gps_fix": true },
  "sensors": {
    "pm1_0_ugm3": 78.0, "pm2_5_ugm3": 115.0, "pm10_ugm3": 164.0,
    "mq135_ppm": 412.5, "temp_c": 24.6, "humidity_pct": 62.1
  },
  "status": { "mq135_warmed_up": true, "sample_window": 10, "uptime_ms": 123456 }
}
```

Differences from the dossier example that the dashboard should handle:

- Values that aren't available are `null`: `lat`/`lng` without a GPS fix, `mq135_ppm` during the 2-minute heater warm-up, PM values if the PMS5003 stops sending, `timestamp_utc` before the clock is set by GPS or NTP.
- PM values are 10-sample averages, so they carry one decimal.
- `status.uptime_ms` is extra. It lets the backend order packets that were recorded before the clock was set.

## How it works

```
loop() ── drain PMS5003 UART ─► frame parser ─► 10-sample moving average ─┐
       ├─ drain GPS UART ─────► TinyGPSPlus (fix, UTC time) ──────────────┤
       └─ scheduler ── every 1 s   MQ-135 sample (after warm-up) ─► Rs avg ┤
                    ├─ every 2.5 s DHT22 read (temp/RH for MQ-135 drift)  │
                    ├─ every 1 s   OLED refresh                           │
                    ├─ every 10 s  build JSON ◄───────────────────────────┘
                    │              → print to Serial, push into RAM queue
                    └─ every 1 s   Wi-Fi upkeep, POST oldest queued packet
```

- **No `delay()` anywhere.** A cooperative scheduler runs periodic jobs from `millis()`, so the sensor UARTs are drained on every pass.
- **Offline buffering:** every packet goes into a RAM ring buffer (90 packets, about 15 minutes) and is sent oldest-first. If Wi-Fi drops on a field walk, packets wait there. When the buffer is full the oldest are overwritten.
- **Clock:** set from GPS time, or from NTP when Wi-Fi is up.
- **MQ-135:** readings start after a 120 s warm-up. Rs is corrected for temperature and humidity using the DHT22 when one is fitted, averaged, then converted to a CO2-equivalent ppm. Without a DHT22 the correction uses fixed defaults of 20 C / 33 % RH (factor about 1.0), so the ppm figure follows the weather: between a mild morning (25 C / 50 % RH) and a hot, humid afternoon (32 C / 75 % RH) it can shift by about 20 %. Running `cal` in the same kind of weather you measure in absorbs most of the offset. This is an indicative gas index; the MQ-135 can't tell CO, NOx, NH3 and benzene apart.
- **Running without the DHT22 (default):** `AQ_HAS_DHT22` in `include/config.h` is `0`, so the node needs no DHT22 at all. Telemetry sends `"temp_c": null, "humidity_pct": null`, the OLED shows `--C --%RH`, and the dashboard simply has no temperature or humidity points. PM values are the raw PMS5003 atmospheric readings; the firmware applies no humidity correction to PM either way, so expect PM2.5 to read high in fog or very humid air (above about 70-80 % RH). To use a DHT22 later, wire it to GPIO27 and set `AQ_HAS_DHT22` to `1`.

## Serial commands

Type into the serial monitor:

- `status` prints sensor health (PMS5003 frame and checksum counts, GPS fix and satellites, DHT22, OLED, Wi-Fi, queue size, last HTTP status).
- `cal` calibrates the MQ-135 in clean outdoor air, after warm-up. It sets R0 so the current reading equals 420 ppm and saves it to flash. Do this after the 24-hour burn-in in Phase 3.

## Code layout

| Path | What |
|---|---|
| `lib/aq_core/` | Plain C++ logic with no Arduino dependency, unit tested on the PC: PMS5003 frame parser, moving average, offline packet buffer, scheduler, MQ-135 maths, JSON builder, UTC time helpers |
| `src/sensors/` | One driver per sensor: PMS5003, NEO-6M, MQ-135, DHT22 |
| `src/display/` | OLED screen |
| `src/net/` | Wi-Fi and HTTP uplink with the offline queue |
| `src/main.cpp` | Wiring it together: scheduler jobs, payload, serial console |
| `include/config.h` | Pins, timings, buffer sizes, calibration constants |
| `test/` | Unity tests for `lib/aq_core` (`pio test -e native`) |

## Known limits and next steps

- The offline queue is in RAM, so it is lost on power-off. Saving it to LittleFS is the next step if field walks go beyond 15 minutes without coverage.
- HTTPS uploads don't verify the server certificate yet (`setInsecure()`). Pin the server's CA in `src/net/uplink.cpp` before a public deployment.
- A ThingSpeak fallback (dossier option A) belongs in Phase 2 alongside the ingest API.
