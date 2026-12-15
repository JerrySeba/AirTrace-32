"""AirTrace 32 ingestion API and heatmap dashboard server.

Accepts the telemetry JSON payload from dossier section 5, stores it in a
Google Sheet (SQLite only for local testing without Google credentials), and
serves the Leaflet heatmap page plus JSON and CSV read endpoints.

Readings arrive two ways: the node POSTs them itself over Wi-Fi, or the
dashboard page reads them from the node over Bluetooth (or USB) in the
browser and POSTs them here (static/live.js).

Run from the dashboard/ folder:
    uvicorn server.app:app --reload --host 0.0.0.0 --port 8000
"""

from __future__ import annotations

import csv
import io
import logging
import os
import threading
import urllib.parse
import urllib.request
from datetime import datetime, timezone
from pathlib import Path
from typing import Iterator, Literal, Optional, Union

from fastapi import BackgroundTasks, FastAPI, Header, HTTPException, Query
from fastapi.responses import FileResponse, JSONResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field, field_validator

from server.storage import COLUMNS, Store, StorageSetupError, iso, store_from_env

log = logging.getLogger("airtrace")

BASE_DIR = Path(__file__).resolve().parent.parent
STATIC_DIR = BASE_DIR / "static"
DEFAULT_DB = BASE_DIR / "airtrace.db"  # used unless GOOGLE_SHEET_ID is set (see storage.py)
# Optional shared secret. When set, POSTs must send header "X-API-Key: <value>".
API_KEY = os.environ.get("AIRTRACE_API_KEY") or None
# Optional ThingSpeak fallback (dossier Option A). When set, every accepted
# reading is also forwarded to this ThingSpeak channel.
THINGSPEAK_WRITE_KEY = os.environ.get("THINGSPEAK_WRITE_KEY") or None
THINGSPEAK_URL = "https://api.thingspeak.com/update"

METRICS = {
    "pm1_0": "pm1_0_ugm3",
    "pm2_5": "pm2_5_ugm3",
    "pm10": "pm10_ugm3",
    "mq135": "mq135_ppm",
}
MetricName = Literal["pm1_0", "pm2_5", "pm10", "mq135"]

CSV_COLUMNS = COLUMNS


# --------------------------------------------------------------------------
# Payload schema (dossier section 5)
# --------------------------------------------------------------------------

class Location(BaseModel):
    # null until the GPS has a fix (the firmware sends null rather than 0, 0)
    lat: Optional[float] = Field(default=None, ge=-90, le=90)
    lng: Optional[float] = Field(default=None, ge=-180, le=180)
    gps_fix: bool = False
    # "gps", or "laptop" when the dashboard filled in the browser's position
    # for a node without a fix. Worked out from gps_fix when missing.
    source: Optional[Literal["gps", "laptop"]] = None


class Sensors(BaseModel):
    pm1_0_ugm3: Optional[float] = Field(default=None, ge=0, le=2000)
    pm2_5_ugm3: Optional[float] = Field(default=None, ge=0, le=2000)
    pm10_ugm3: Optional[float] = Field(default=None, ge=0, le=2000)
    mq135_ppm: Optional[float] = Field(default=None, ge=0, le=10000)


class Status(BaseModel):
    mq135_warmed_up: bool = False
    sample_window: int = Field(default=10, ge=1)


class Reading(BaseModel):
    device_id: str = Field(min_length=1, max_length=64)
    # null when the node's clock isn't set yet (no GPS time, no NTP); the
    # server then uses the time the reading arrived.
    timestamp_utc: Optional[datetime] = None
    location: Location = Location()
    sensors: Sensors
    status: Status = Status()
    # How it reached the server. The node's own Wi-Fi POSTs leave it out.
    via: Literal["wifi", "bluetooth", "usb"] = "wifi"

    @field_validator("timestamp_utc")
    @classmethod
    def to_utc(cls, v: Optional[datetime]) -> Optional[datetime]:
        # Naive timestamps are assumed to already be UTC.
        if v is None:
            return None
        if v.tzinfo is None:
            return v.replace(tzinfo=timezone.utc)
        return v.astimezone(timezone.utc)


# --------------------------------------------------------------------------
# Storage
# --------------------------------------------------------------------------

_store: Optional[Store] = None
_store_lock = threading.Lock()


def get_store() -> Store:
    """Created on first use, so a bad Google setting shows up as a clear
    error on the request instead of crashing the whole app at import."""
    global _store
    with _store_lock:
        if _store is None:
            _store = store_from_env(DEFAULT_DB)
        return _store


def insert_readings(readings: list[Reading]) -> int:
    """Insert readings, skipping exact duplicates (same device + timestamp).

    Duplicates are expected when the node flushes its offline buffer after a
    Wi-Fi drop and some packets had already reached the server.
    """
    now = iso(datetime.now(timezone.utc))
    rows = []
    for r in readings:
        loc = r.location
        located = loc.lat is not None and loc.lng is not None
        source = (loc.source or ("gps" if loc.gps_fix else "laptop")) if located else None
        rows.append({
            "device_id": r.device_id,
            "timestamp_utc": iso(r.timestamp_utc) if r.timestamp_utc else now,
            "received_utc": now,
            "lat": loc.lat if located else None, "lng": loc.lng if located else None,
            "gps_fix": int(loc.gps_fix), "location_source": source,
            "pm1_0_ugm3": r.sensors.pm1_0_ugm3, "pm2_5_ugm3": r.sensors.pm2_5_ugm3,
            "pm10_ugm3": r.sensors.pm10_ugm3, "mq135_ppm": r.sensors.mq135_ppm,
            "mq135_warmed_up": int(r.status.mq135_warmed_up),
            "sample_window": r.status.sample_window,
            "via": r.via,
        })
    return get_store().insert(rows)


def row_to_payload(row: dict) -> dict:
    """Turn a DB row back into the dossier's nested JSON shape."""
    return {
        "id": row["id"],
        "device_id": row["device_id"],
        "timestamp_utc": row["timestamp_utc"],
        "received_utc": row["received_utc"],
        "location": {"lat": row["lat"], "lng": row["lng"], "gps_fix": bool(row["gps_fix"]),
                     "source": row.get("location_source")},
        "sensors": {k: row[k] for k in ("pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm")},
        "status": {
            "mq135_warmed_up": bool(row["mq135_warmed_up"]),
            "sample_window": row["sample_window"],
        },
        "via": row.get("via"),
    }


# --------------------------------------------------------------------------
# ThingSpeak fallback
# --------------------------------------------------------------------------

def forward_to_thingspeak(readings: list[Reading]) -> None:
    """Field map: 1 PM1.0, 2 PM2.5, 3 PM10, 4 MQ-135, 7 lat, 8 lng (5 and 6 unused).

    ThingSpeak free accounts accept one update every 15 s per channel, so only
    the newest reading in a batch is sent.
    """
    if not THINGSPEAK_WRITE_KEY or not readings:
        return
    r = readings[-1]
    stamped = [x for x in readings if x.timestamp_utc]
    if stamped:
        r = max(stamped, key=lambda x: x.timestamp_utc)
    s = r.sensors
    fields = {
        "api_key": THINGSPEAK_WRITE_KEY,
        "created_at": iso(r.timestamp_utc) if r.timestamp_utc else None,
        "field1": s.pm1_0_ugm3, "field2": s.pm2_5_ugm3, "field3": s.pm10_ugm3,
        "field4": s.mq135_ppm, "field7": r.location.lat, "field8": r.location.lng,
    }
    data = urllib.parse.urlencode({k: v for k, v in fields.items() if v is not None}).encode()
    try:
        with urllib.request.urlopen(THINGSPEAK_URL, data=data, timeout=10) as resp:
            if resp.read().strip() == b"0":
                log.warning("ThingSpeak rejected the update (rate limit or bad key)")
    except Exception as exc:  # network trouble must never break ingestion
        log.warning("ThingSpeak forward failed: %s", exc)


# --------------------------------------------------------------------------
# API
# --------------------------------------------------------------------------

app = FastAPI(
    title="AirTrace 32 API",
    description="Ingests ESP32 air quality telemetry and serves the heatmap dashboard.",
    version="0.1.0",
)


CONFIG_VARS = ("GOOGLE_SHEET_ID", "GOOGLE_SERVICE_ACCOUNT_JSON", "AIRTRACE_API_KEY")


def config_seen() -> dict:
    """Which settings this deployment can see (never their values)."""
    return {name: bool(os.environ.get(name)) for name in CONFIG_VARS}


@app.exception_handler(StorageSetupError)
def storage_setup_error(_request, exc: StorageSetupError) -> JSONResponse:
    log.error("Storage setup: %s", exc)
    return JSONResponse(status_code=503, content={"detail": str(exc), "settings_found": config_seen()})


@app.exception_handler(Exception)
def unexpected_error(_request, exc: Exception) -> JSONResponse:
    # Shows the error in the browser instead of a bare "Internal Server Error";
    # the full traceback is in Vercel's Logs tab.
    log.exception("Unhandled error")
    return JSONResponse(status_code=500, content={
        "detail": f"{type(exc).__name__}: {exc}", "settings_found": config_seen()})


@app.post("/api/readings", status_code=201)
def ingest(
    payload: Union[Reading, list[Reading]],
    background: BackgroundTasks,
    x_api_key: Optional[str] = Header(default=None),
) -> dict:
    """Accept one reading, or a JSON array of readings (offline buffer flush)."""
    if API_KEY and x_api_key != API_KEY:
        raise HTTPException(status_code=401, detail="Missing or wrong X-API-Key header")
    readings = payload if isinstance(payload, list) else [payload]
    if len(readings) > 5000:
        raise HTTPException(status_code=413, detail="Send at most 5000 readings per request")
    inserted = insert_readings(readings)
    background.add_task(forward_to_thingspeak, readings)
    return {"received": len(readings), "inserted": inserted,
            "duplicates": len(readings) - inserted}


@app.get("/api/readings")
def list_readings(
    device_id: Optional[str] = None,
    since: Optional[datetime] = None,
    until: Optional[datetime] = None,
    limit: int = Query(default=500, ge=1, le=50000),
) -> list[dict]:
    """Newest first."""
    rows = get_store().rows(device_id, since, until, newest_first=True, limit=limit)
    return [row_to_payload(r) for r in rows]


@app.get("/api/heatmap")
def heatmap(
    metric: MetricName = "pm2_5",
    device_id: Optional[str] = None,
    since: Optional[datetime] = None,
    until: Optional[datetime] = None,
    limit: int = Query(default=20000, ge=1, le=200000),
) -> dict:
    """Compact [lat, lng, value] triples for the map. Only readings with a position
    (the node's GPS fix, or the laptop's position for Bluetooth/USB readings)."""
    col = METRICS[metric]
    rows = get_store().rows(device_id, since, until, located_only=True, not_null=col,
                            newest_first=True, limit=limit)
    return {"metric": metric, "count": len(rows),
            "points": [[r["lat"], r["lng"], r[col]] for r in rows]}


@app.get("/api/devices")
def devices() -> list[dict]:
    """Each device with its reading count and latest reading."""
    return [{"device_id": r["device_id"], "reading_count": n, "latest": row_to_payload(r)}
            for r, n in get_store().devices()]


@app.get("/api/export.csv")
def export_csv(
    device_id: Optional[str] = None,
    since: Optional[datetime] = None,
    until: Optional[datetime] = None,
) -> StreamingResponse:
    """All matching readings, oldest first, as flat CSV for the report."""
    rows = get_store().rows(device_id, since, until)

    def generate() -> Iterator[str]:
        buf = io.StringIO()
        writer = csv.writer(buf)
        writer.writerow(CSV_COLUMNS)
        for row in rows:
            writer.writerow([row[c] for c in CSV_COLUMNS])
            if buf.tell() > 64_000:
                yield buf.getvalue()
                buf.seek(0)
                buf.truncate()
        yield buf.getvalue()

    stamp = datetime.now(timezone.utc).strftime("%Y%m%d-%H%M")
    name = f"airtrace_{device_id or 'all'}_{stamp}.csv"
    return StreamingResponse(generate(), media_type="text/csv",
                             headers={"Content-Disposition": f'attachment; filename="{name}"'})


@app.get("/api/health")
def health() -> dict:
    store = get_store()
    return {"ok": True, "storage": store.kind, "readings": store.count(),
            "thingspeak_forwarding": bool(THINGSPEAK_WRITE_KEY)}


@app.get("/", include_in_schema=False)
def index() -> FileResponse:
    return FileResponse(STATIC_DIR / "index.html")


app.mount("/static", StaticFiles(directory=STATIC_DIR), name="static")
