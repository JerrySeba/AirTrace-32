# AirTrace 32 dashboard (Phase 2)

Ingestion API and street-level heatmap for the AirTrace 32 air quality nodes.
It implements dossier section 5, Option B: a Python FastAPI backend
that accepts the telemetry JSON payload and stores it in a **Google Sheet** (the
project's database; SQLite is only a stand-in for trying it on a laptop without
Google credentials), and a Leaflet.js web page showing a colour-coded pollution
map, live cards for each node, and CSV export for the report.

The page also talks to the node directly: **Connect Bluetooth** reads it over
Bluetooth LE (Web Bluetooth, Chrome or Edge), **USB cable** reads it over the
USB serial port (Web Serial). Every packet is saved through the API into the
Sheet. See "Connect the node to the laptop over Bluetooth" in the
[main README](../README.md) for the steps, including the Linux Chrome flag. A ThingSpeak fallback (Option A) is built in and switched on with one
environment variable.

**To put it online, follow [DEPLOY_VERCEL.md](DEPLOY_VERCEL.md).**

## Quick start on your laptop (no hardware needed)

```bash
cd dashboard
python -m venv .venv && source .venv/bin/activate   # Windows: .venv\Scripts\activate
pip install -r requirements.txt

uvicorn server.app:app --host 0.0.0.0 --port 8000
```

In a second terminal, load a day of fake readings and keep streaming new ones:

```bash
python tools/fake_data.py --live
```

Open http://localhost:8000. The fake nodes walk around Silk Board, KR Puram,
Peenya and Whitefield. Their device ids start with `sim_` so they are easy to
filter out of real survey data. Delete `airtrace.db` to start fresh.

Useful generator options: `--hours 6` (shorter backfill), `--hours 0 --live`
(stream only, which also shows the MQ-135 warm-up state for the first 90 s),
`--sites silk_board,peenya`, `--seed 42` (repeatable data), `--url` (another
server).

## What the page shows

- **Map.** Each spot is coloured by the average MQ-135 gas reading taken near
  it, on a blue-to-red scale (MQ-135 has no official AQI bands). The node has
  no dust (PM) sensor. Readings with no position are stored but kept off the
  map. Bluetooth/USB readings without a GPS fix can take the laptop's position
  (`location_source = laptop`).
- **Live from the node.** Connect over Bluetooth or USB, see the latest
  values, and save them to the Sheet.
- **Node cards.** The latest reading from each device with its AQI band,
  how long ago it reported, and warnings for "no GPS fix" or "MQ-135 still
  warming up". Click a card to fly to that node.
- **Show individual readings.** Dots for ~33 m grid cells with the average
  value and reading count in a popup.
- **Download CSV.** Exports every reading for the chosen device and time
  window, oldest first, one flat row per reading.
- Auto-refreshes every 15 seconds.

Why not a plain leaflet.heat layer? leaflet.heat colours by how many points
overlap, so a street the node walked many times turns red even if the air was
clean. For a pollution survey that would mislead, so the map uses a small
custom Leaflet layer that colours by the distance-weighted average value
instead. Leaflet itself is bundled in `static/vendor/`, so the page works
without a CDN. Only the OpenStreetMap background tiles need internet.

## API

Interactive docs are at http://localhost:8000/docs.

| Method | Path | Purpose |
| --- | --- | --- |
| POST | `/api/readings` | Send one reading, or a JSON array of readings |
| GET | `/api/readings` | Readings, newest first. Filters: `device_id`, `since`, `until`, `limit` |
| GET | `/api/heatmap` | `[lat, lng, value]` points for one `metric` (`mq135`, the default) |
| GET | `/api/devices` | Every device with its reading count and latest reading |
| GET | `/api/export.csv` | CSV download. Filters: `device_id`, `since`, `until` |
| GET | `/api/health` | Reading count and whether ThingSpeak forwarding is on |

`since` and `until` are ISO 8601 times, for example `2026-12-12T00:00:00Z`.

### Sending data from the ESP32 (Phase 1 firmware)

POST the section 5 payload as `Content-Type: application/json`:

```json
{
  "device_id": "ece_aqi_node_01",
  "timestamp_utc": "2026-12-12T07:15:00Z",
  "location": { "lat": 12.9177, "lng": 77.6238, "gps_fix": true },
  "sensors": { "mq135_ppm": 412.5 },
  "status": { "mq135_warmed_up": true, "sample_window": 10 }
}
```

- The server answers `201` with `{"received": 1, "inserted": 1, "duplicates": 0}`.
- **Offline buffer flush:** POST a JSON array of buffered packets in one
  request (up to 5000). A reading with the same `device_id` and
  `timestamp_utc` as one already stored is skipped, so re-sending after a
  dropped connection is safe.
- Any sensor value may be `null` (for example `mq135_ppm` during warm-up).
- `lat`/`lng` may be `null` (no GPS fix): stored, kept off the map.
- `timestamp_utc` may be `null` (node clock not set yet): the arrival time is used.
- Optional extras: `"via": "bluetooth" | "usb" | "wifi"` (default `wifi`) and
  `location.source: "gps" | "laptop"`. The dashboard page sets both.
- Timestamps with an offset such as `+05:30` are converted to UTC.
  A timestamp with no zone is treated as UTC.
- Bad payloads get `422` with the reason, for example a latitude out of range.

From the field, the node needs to reach the server over the internet. For
bench testing on the same Wi-Fi, run uvicorn with `--host 0.0.0.0` and point
the node at `http://<laptop-ip>:8000/api/readings`.

## Settings

Set these as environment variables before starting uvicorn.

| Variable | Default | Effect |
| --- | --- | --- |
| `AIRTRACE_DB` | `dashboard/airtrace.db` | SQLite file path (when no Google Sheet is set) |
| `GOOGLE_SHEET_ID` | not set | The Google Sheet that holds the readings. Set it (always on Vercel); without it a local SQLite file stands in |
| `GOOGLE_SERVICE_ACCOUNT_JSON` | not set | The service account key file's full JSON text (needed with `GOOGLE_SHEET_ID`) |
| `GOOGLE_SHEET_TAB` | `readings` | Worksheet tab to use; created if missing |
| `AIRTRACE_API_KEY` | not set | If set, POSTs must send header `X-API-Key: <value>` (`fake_data.py --api-key`) |
| `THINGSPEAK_WRITE_KEY` | not set | If set, each POST also forwards its newest reading to ThingSpeak |

ThingSpeak field map: 4 MQ-135, 7 latitude, 8 longitude (1–3 were the
removed PM values and 5–6 the removed DHT22; they are left empty so existing
channels keep their layout). Free channels accept one update every
15 s, so only the newest reading of each POST is forwarded. ThingSpeak errors
are logged and never block the main database.

## Storage

`server/storage.py` has two stores with the same interface. With
`GOOGLE_SHEET_ID` set, each reading becomes one row in the Sheet (header in
row 1, same columns as the CSV export minus `id`):
`device_id, timestamp_utc, received_utc, lat, lng, gps_fix, location_source,
mq135_ppm, mq135_warmed_up, sample_window, via`.
Columns are matched by the header names, for reading and for writing, so
extra note columns are fine and a tab from an older version keeps working
(its PM columns simply stay empty; you can delete them). A tab missing one of
these columns is refused with a message: clear it or set `GOOGLE_SHEET_TAB`
to a new tab name. Without `GOOGLE_SHEET_ID`, SQLite is used. The
duplicate check and all filtering work the same in both. The Sheet is read at
most once every 10 s per server instance to stay inside Google's quota of 60
reads a minute. If the Google settings are wrong, the API answers `503` with
a message that says what to fix, and the dashboard shows it at the top right.

## Tests

```bash
pip install -r requirements-dev.txt
python -m pytest
```

Every API test runs twice, once against SQLite and once against a fake
Google worksheet.
