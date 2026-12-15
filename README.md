# AirTrace 32

Portable ESP32 air quality node for street-level pollution heatmaps of Bengaluru hotspots (SDG 9 community project). It measures a gas index (MQ-135), optionally PM1.0, PM2.5 and PM10 (PMS5003), and geo-tags every reading with GPS (NEO-6M). Readings show on an I2C character LCD (16x2 by default, 20x4 works too) and go to the dashboard as JSON.

```
ESP32 node ──Bluetooth LE──► dashboard page in Chrome on the laptop ──► API ──► Google Sheet
           └─USB cable─────►  (same page, "USB cable" button)              │
           └─Wi-Fi (optional, if secrets.h is set) ───────────────────────►┘
```

- **Firmware** (this folder): classic ESP32 (ESP32 Dev Module / WROOM-32, not the S3).
- **Dashboard** ([`dashboard/`](dashboard/README.md)): FastAPI + Leaflet heatmap, with **Google Sheets as the database**. It reads the node live over Bluetooth in the browser and saves each reading to the Sheet. To put it online, see [dashboard/DEPLOY_VERCEL.md](dashboard/DEPLOY_VERCEL.md).

## Quick start with the Arduino IDE

1. Install the board package: *Tools → Board → Boards Manager*, search **esp32** (by Espressif), install 3.x.
2. Install libraries (*Tools → Manage Libraries*): **NimBLE-Arduino** (h2zero, 2.x), **LiquidCrystal I2C** (Frank de Brabander), **TinyGPSPlus** (Mikal Hart). The DHT and Adafruit SSD1306/GFX libraries are no longer needed.
3. The sketch is ready in [`arduino/AirTrace32/`](arduino/AirTrace32/). Open `arduino/AirTrace32/AirTrace32.ino`. (It is generated from `src/`, `include/` and `lib/`; after changing those, run `python tools/make_arduino_sketch.py`.)
4. *Tools → Board*: **ESP32 Dev Module**. *Port*: `/dev/ttyUSB0`. Leave *Partition Scheme* on the default. Upload.
5. Serial Monitor at 115200: a JSON packet prints every 10 s, and `[ble] advertising as "AirTrace-32"` shows Bluetooth is up. The LCD shows the gas reading on the top row and `GPS … BT --` on the second until the laptop connects (`BT ok`).

Optional Wi-Fi uploads: copy `include/secrets.example.h` to `arduino/AirTrace32/secrets.h` (or `include/secrets.h` and re-run the script), fill it in, and set *Partition Scheme* to **Minimal SPIFFS (1.9MB APP with OTA/190KB SPIFFS)**, because Wi-Fi and Bluetooth together are about 1.35 MB.

## Quick start with PlatformIO

1. Install [PlatformIO](https://platformio.org/install) (VS Code extension or `pip install platformio`).
2. Optional, for Wi-Fi uploads: `cp include/secrets.example.h include/secrets.h` and fill in your Wi-Fi and the dashboard URL. Without it the node sends over Bluetooth and USB only.
3. Build and flash: `pio run -e esp32dev -t upload`
4. Watch the output: `pio device monitor` (115200 baud).
5. Run the unit tests on your PC (no board needed): `pio test -e native`

## Connect the node to the laptop over Bluetooth

1. Power the node. Open the dashboard (your Vercel link, or `http://localhost:8000`) in **Google Chrome or Microsoft Edge** on the laptop.
2. Click **Connect Bluetooth**, pick **AirTrace-32** in Chrome's list, click **Pair**. That is the pairing step: don't pair it in the operating system's Bluetooth settings first (an OS-paired BLE device can be hidden from Chrome's list).
3. The panel shows the live values. Every packet (every 10 s) is saved to the Google Sheet and appears on the map. Leave "Use this laptop's location" ticked for indoor demos: readings without a GPS fix are then placed at the laptop's position and marked `location_source = laptop` in the Sheet.
4. If the link drops, the page reconnects by itself. Readings that couldn't be saved (no internet) wait in the browser and are sent later.

**Linux:** Chrome hides Web Bluetooth behind a flag there. Open `chrome://flags/#enable-experimental-web-platform-features`, set it to **Enabled**, restart Chrome, and make sure Bluetooth is on (`bluetoothctl power on`). Use Google Chrome, not the Snap build of Chromium. If Bluetooth won't cooperate, the **USB cable** button reads the same packets over the USB cable (close the Arduino Serial Monitor first).

Bluetooth details: BLE GATT service `4fc40001-42e0-47d1-baa9-d6aa65a07eb1`, characteristic `4fc40002-…` (read + notify). Each notification carries a piece of the JSON packet; a newline ends the packet. See [`src/net/ble_link.h`](src/net/ble_link.h).

## Wiring (ESP32-WROOM-32 DevKit)

These are the pins verified on the bench on 15 Dec 2026. There is no temperature/humidity sensor; the DHT22 was removed.

| Part | Signal | ESP32 pin | Power |
|---|---|---|---|
| NEO-6M GPS | GPS TX → RX2 / GPS RX ← TX2 | GPIO16 / GPIO17 | 5 V (VIN; breakout has its own regulator) |
| MQ-135 | AO → 10 kΩ → GPIO34, GPIO34 → 10 kΩ → GND | GPIO34 (ADC1) | 5 V (VIN) |
| I2C character LCD, PCF8574 backpack (0x27 or 0x3F) | SDA / SCL | GPIO21 / GPIO22 | 5 V (VIN), **not** 3V3 |
| PMS5003 (optional) | PMS TX → RX1 / PMS RX ← TX1 | GPIO26 / GPIO25 | 5 V |

Without a PMS5003 the PM values are sent as `null` and the dashboard maps the MQ-135 reading instead (pick "MQ-135 gas" in the Pollutant list).

All pins and the divider values are set in [`include/config.h`](include/config.h). Before the first real readings:

- **MQ-135 load resistor:** read the small SMD resistor next to the sensor on your module. `102` = 1 kΩ, `103` = 10 kΩ. Set `MQ135_LOAD_KOHM` to match. The firmware already accounts for the divider sitting in parallel with it.
- **5 V rail:** measure it once with a multimeter and put the value in `MQ135_SUPPLY_V`. Boost modules often give 5.1 to 5.2 V.
- **LCD shows only the backlight:** check VCC goes to VIN (5 V). On 3V3 the backlight glows but the characters can't show. Then turn the blue contrast potentiometer on the back with a small screwdriver until the character boxes appear, and back off until the text is clear. The SDA and SCL order on the backpack header varies between modules, so read the labels. Boot prints `[lcd] found at 0x27` (or `0x3F`); for a 20x4 module set `LCD_COLS 20` and `LCD_ROWS 4`.
- **LCD pull-ups:** most backpacks pull SDA/SCL up to their own 5 V supply, and ESP32 pins are 3.3 V. It usually works, but the safe fix is to remove the backpack's two 4.7 kΩ pull-up resistors (the ESP32's internal pull-ups and short wires are enough at 100 kHz) or add an I2C level shifter.
- Use a WROOM board, not WROVER (GPIO16/17 are taken by PSRAM there). ESP32-C6 and S3 boards need a different pin map.

## Telemetry JSON

Matches the schema in the project dossier (section 5). The same packet is printed to Serial, sent over Bluetooth, and (with Wi-Fi) posted with `Content-Type: application/json` to `INGEST_URL`:

```json
{
  "device_id": "ece_aqi_node_01",
  "timestamp_utc": "2026-12-12T07:15:00Z",
  "location": { "lat": 12.917700, "lng": 77.623800, "gps_fix": true },
  "sensors": {
    "pm1_0_ugm3": 78.0, "pm2_5_ugm3": 115.0, "pm10_ugm3": 164.0,
    "mq135_ppm": 412.5
  },
  "status": { "mq135_warmed_up": true, "sample_window": 10, "uptime_ms": 123456 }
}
```

Differences from the dossier example that the dashboard should handle:

- Values that aren't available are `null`: `lat`/`lng` without a GPS fix, `mq135_ppm` during the 2-minute heater warm-up, PM values without a PMS5003, `timestamp_utc` before the clock is set by GPS or NTP. The dashboard fills in the laptop's time (and, if allowed, position) for Bluetooth/USB readings, and the arrival time for Wi-Fi ones.
- PM values are 10-sample averages, so they carry one decimal.
- `status.uptime_ms` is extra. It lets the backend order packets that were recorded before the clock was set.

## How it works

```
loop() ── drain PMS5003 UART ─► frame parser ─► 10-sample moving average ─┐
       ├─ drain GPS UART ─────► TinyGPSPlus (fix, UTC time) ──────────────┤
       ├─ Bluetooth: send queued notification pieces                       │
       └─ scheduler ── every 1 s   MQ-135 sample (after warm-up) ─► Rs avg ┤
                    ├─ every 1 s   LCD refresh                            │
                    ├─ every 10 s  build JSON ◄───────────────────────────┘
                    │              → print to Serial, publish over Bluetooth,
                    │                push into the Wi-Fi RAM queue (if Wi-Fi is on)
                    └─ every 1 s   Wi-Fi upkeep, POST oldest queued packet
```

- **No `delay()` anywhere.** A cooperative scheduler runs periodic jobs from `millis()`, so the sensor UARTs are drained on every pass.
- **Offline buffering (Wi-Fi):** every packet goes into a RAM ring buffer (90 packets, about 15 minutes) and is sent oldest-first. If Wi-Fi drops on a field walk, packets wait there. When the buffer is full the oldest are overwritten.
- **Clock:** set from GPS time, or from NTP when Wi-Fi is up.
- **MQ-135:** readings start after a 120 s warm-up. Rs is averaged, then converted to a CO2-equivalent ppm. There is no temperature or humidity sensor, so the reading drifts with the weather (roughly 20 % between a mild morning and a hot, humid afternoon); running `cal` in the same kind of weather you measure in absorbs most of that. This is an indicative gas index; the MQ-135 can't tell CO, NOx, NH3 and benzene apart.

## Serial commands

Type into the serial monitor:

- `status` prints sensor health (PMS5003 frame and checksum counts, GPS fix and satellites, LCD and its address, Bluetooth connection and MTU, Wi-Fi, queue size, last HTTP status).
- `cal` calibrates the MQ-135 in clean outdoor air, after warm-up. It sets R0 so the current reading equals 420 ppm and saves it to flash. Do this after the 24-hour burn-in in Phase 3.

## Code layout

| Path | What |
|---|---|
| `lib/aq_core/` | Plain C++ logic with no Arduino dependency, unit tested on the PC: PMS5003 frame parser, LCD text layout, moving average, offline packet buffer, scheduler, MQ-135 maths, JSON builder, UTC time helpers |
| `src/sensors/` | One driver per sensor: PMS5003, NEO-6M, MQ-135 |
| `src/display/` | I2C character LCD (text layout in `lib/aq_core/lcd_layout`) |
| `src/net/` | Bluetooth LE link (`ble_link`), optional Wi-Fi/HTTP uplink with the offline queue |
| `src/main.cpp` | Wiring it together: scheduler jobs, payload, serial console |
| `include/config.h` | Pins, timings, buffer sizes, calibration constants |
| `test/` | Unity tests for `lib/aq_core` (`pio test -e native`) |
| `arduino/AirTrace32/` | Generated Arduino IDE sketch (`python tools/make_arduino_sketch.py`) |
| `dashboard/` | Web app, API and Google Sheets storage |

## Known limits and next steps

- The offline queue is in RAM, so it is lost on power-off. Saving it to LittleFS is the next step if field walks go beyond 15 minutes without coverage.
- HTTPS uploads don't verify the server certificate yet (`setInsecure()`). Pin the server's CA in `src/net/uplink.cpp` before a public deployment.
- The Bluetooth link has no PIN: anyone nearby with Chrome could read the (non-secret) readings. It can't change anything on the node.
