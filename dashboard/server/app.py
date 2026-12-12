"""AirTrace 32 ingestion API and heatmap dashboard server.

Accepts the telemetry JSON payload from dossier section 5, stores it in SQLite,
and serves the Leaflet heatmap page plus JSON and CSV read endpoints.

Run from the dashboard/ folder:
    uvicorn server.app:app --reload --host 0.0.0.0 --port 8000
"""

from __future__ import annotations

import csv
import io
import logging
import os
import sqlite3
import threading
import urllib.parse
import urllib.request
from contextlib import contextmanager
from datetime import datetime, timezone
from pathlib import Path
from typing import Iterator, Literal, Optional, Union

from fastapi import BackgroundTasks, FastAPI, Header, HTTPException, Query
from fastapi.responses import FileResponse, StreamingResponse
from fastapi.staticfiles import StaticFiles
from pydantic import BaseModel, Field, field_validator

log = logging.getLogger("airtrace")

BASE_DIR = Path(__file__).resolve().parent.parent
STATIC_DIR = BASE_DIR / "static"
DB_PATH = Path(os.environ.get("AIRTRACE_DB", BASE_DIR / "airtrace.db"))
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
    "temp": "temp_c",
    "humidity": "humidity_pct",
}
MetricName = Literal["pm1_0", "pm2_5", "pm10", "mq135", "temp", "humidity"]

CSV_COLUMNS = [
    "id", "device_id", "timestamp_utc", "received_utc", "lat", "lng", "gps_fix",
    "pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm", "temp_c",
    "humidity_pct", "mq135_warmed_up", "sample_window",
]


# --------------------------------------------------------------------------
# Payload schema (dossier section 5)
# --------------------------------------------------------------------------

class Location(BaseModel):
    lat: float = Field(ge=-90, le=90)
    lng: float = Field(ge=-180, le=180)
    gps_fix: bool = True


class Sensors(BaseModel):
    pm1_0_ugm3: Optional[float] = Field(default=None, ge=0, le=2000)
    pm2_5_ugm3: Optional[float] = Field(default=None, ge=0, le=2000)
    pm10_ugm3: Optional[float] = Field(default=None, ge=0, le=2000)
    mq135_ppm: Optional[float] = Field(default=None, ge=0, le=10000)
    temp_c: Optional[float] = Field(default=None, ge=-40, le=85)
    humidity_pct: Optional[float] = Field(default=None, ge=0, le=100)


class Status(BaseModel):
    mq135_warmed_up: bool = False
    sample_window: int = Field(default=10, ge=1)


class Reading(BaseModel):
    device_id: str = Field(min_length=1, max_length=64)
    timestamp_utc: datetime
    location: Location
    sensors: Sensors
    status: Status = Status()

    @field_validator("timestamp_utc")
    @classmethod
    def to_utc(cls, v: datetime) -> datetime:
        # Naive timestamps are assumed to already be UTC.
        if v.tzinfo is None:
            return v.replace(tzinfo=timezone.utc)
        return v.astimezone(timezone.utc)


def iso(dt: datetime) -> str:
    return dt.astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


# --------------------------------------------------------------------------
# Database
# --------------------------------------------------------------------------

SCHEMA = """
CREATE TABLE IF NOT EXISTS readings (
    id              INTEGER PRIMARY KEY AUTOINCREMENT,
    device_id       TEXT    NOT NULL,
    timestamp_utc   TEXT    NOT NULL,
    received_utc    TEXT    NOT NULL,
    lat             REAL    NOT NULL,
    lng             REAL    NOT NULL,
    gps_fix         INTEGER NOT NULL,
    pm1_0_ugm3      REAL,
    pm2_5_ugm3      REAL,
    pm10_ugm3       REAL,
    mq135_ppm       REAL,
    temp_c          REAL,
    humidity_pct    REAL,
    mq135_warmed_up INTEGER NOT NULL,
    sample_window   INTEGER NOT NULL,
    UNIQUE (device_id, timestamp_utc)
);
CREATE INDEX IF NOT EXISTS idx_readings_ts ON readings (timestamp_utc);
CREATE INDEX IF NOT EXISTS idx_readings_dev_ts ON readings (device_id, timestamp_utc);
"""

_init_lock = threading.Lock()
_initialised: set[str] = set()


@contextmanager
def db() -> Iterator[sqlite3.Connection]:
    path = str(DB_PATH)
    conn = sqlite3.connect(path, timeout=10)
    conn.row_factory = sqlite3.Row
    try:
        with _init_lock:
            if path not in _initialised:
                conn.execute("PRAGMA journal_mode=WAL")
                conn.executescript(SCHEMA)
                _initialised.add(path)
        yield conn
        conn.commit()
    finally:
        conn.close()


def insert_readings(readings: list[Reading]) -> int:
    """Insert readings, skipping exact duplicates (same device + timestamp).

    Duplicates are expected when the node flushes its offline buffer after a
    Wi-Fi drop and some packets had already reached the server.
    """
    now = iso(datetime.now(timezone.utc))
    rows = [
        (
            r.device_id, iso(r.timestamp_utc), now,
            r.location.lat, r.location.lng, int(r.location.gps_fix),
            r.sensors.pm1_0_ugm3, r.sensors.pm2_5_ugm3, r.sensors.pm10_ugm3,
            r.sensors.mq135_ppm, r.sensors.temp_c, r.sensors.humidity_pct,
            int(r.status.mq135_warmed_up), r.status.sample_window,
        )
        for r in readings
    ]
    with db() as conn:
        before = conn.total_changes
        conn.executemany(
            """INSERT OR IGNORE INTO readings (
                device_id, timestamp_utc, received_utc, lat, lng, gps_fix,
                pm1_0_ugm3, pm2_5_ugm3, pm10_ugm3, mq135_ppm, temp_c,
                humidity_pct, mq135_warmed_up, sample_window
            ) VALUES (?,?,?,?,?,?,?,?,?,?,?,?,?,?)""",
            rows,
        )
        return conn.total_changes - before


def build_filter(
    device_id: Optional[str], since: Optional[datetime], until: Optional[datetime],
    gps_only: bool = False,
) -> tuple[str, list]:
    clauses, params = [], []
    if device_id:
        clauses.append("device_id = ?")
        params.append(device_id)
    if since:
        clauses.append("timestamp_utc >= ?")
        params.append(iso(since if since.tzinfo else since.replace(tzinfo=timezone.utc)))
    if until:
        clauses.append("timestamp_utc <= ?")
        params.append(iso(until if until.tzinfo else until.replace(tzinfo=timezone.utc)))
    if gps_only:
        clauses.append("gps_fix = 1")
    where = ("WHERE " + " AND ".join(clauses)) if clauses else ""
    return where, params


def row_to_payload(row: sqlite3.Row) -> dict:
    """Turn a DB row back into the dossier's nested JSON shape."""
    return {
        "id": row["id"],
        "device_id": row["device_id"],
        "timestamp_utc": row["timestamp_utc"],
        "received_utc": row["received_utc"],
        "location": {"lat": row["lat"], "lng": row["lng"], "gps_fix": bool(row["gps_fix"])},
        "sensors": {k: row[k] for k in (
            "pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm", "temp_c", "humidity_pct")},
        "status": {
            "mq135_warmed_up": bool(row["mq135_warmed_up"]),
            "sample_window": row["sample_window"],
        },
    }


# --------------------------------------------------------------------------
# ThingSpeak fallback
# --------------------------------------------------------------------------

def forward_to_thingspeak(readings: list[Reading]) -> None:
    """Field map: 1 PM1.0, 2 PM2.5, 3 PM10, 4 MQ-135, 5 temp, 6 humidity, 7 lat, 8 lng.

    ThingSpeak free accounts accept one update every 15 s per channel, so only
    the newest reading in a batch is sent.
    """
    if not THINGSPEAK_WRITE_KEY or not readings:
        return
    r = max(readings, key=lambda x: x.timestamp_utc)
    s = r.sensors
    fields = {
        "api_key": THINGSPEAK_WRITE_KEY,
        "created_at": iso(r.timestamp_utc),
        "field1": s.pm1_0_ugm3, "field2": s.pm2_5_ugm3, "field3": s.pm10_ugm3,
        "field4": s.mq135_ppm, "field5": s.temp_c, "field6": s.humidity_pct,
        "field7": r.location.lat, "field8": r.location.lng,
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
    where, params = build_filter(device_id, since, until)
    with db() as conn:
        rows = conn.execute(
            f"SELECT * FROM readings {where} ORDER BY timestamp_utc DESC LIMIT ?",
            [*params, limit],
        ).fetchall()
    return [row_to_payload(r) for r in rows]


@app.get("/api/heatmap")
def heatmap(
    metric: MetricName = "pm2_5",
    device_id: Optional[str] = None,
    since: Optional[datetime] = None,
    until: Optional[datetime] = None,
    limit: int = Query(default=20000, ge=1, le=200000),
) -> dict:
    """Compact [lat, lng, value] triples for leaflet.heat. Only readings with a GPS fix."""
    col = METRICS[metric]
    where, params = build_filter(device_id, since, until, gps_only=True)
    where += (" AND " if where else "WHERE ") + f"{col} IS NOT NULL"
    with db() as conn:
        rows = conn.execute(
            f"SELECT lat, lng, {col} AS v FROM readings {where} "
            f"ORDER BY timestamp_utc DESC LIMIT ?",
            [*params, limit],
        ).fetchall()
    return {"metric": metric, "count": len(rows),
            "points": [[r["lat"], r["lng"], r["v"]] for r in rows]}


@app.get("/api/devices")
def devices() -> list[dict]:
    """Each device with its reading count and latest reading."""
    with db() as conn:
        rows = conn.execute(
            """SELECT r.*, c.n AS reading_count FROM readings r
               JOIN (SELECT device_id, MAX(timestamp_utc) AS ts, COUNT(*) AS n
                     FROM readings GROUP BY device_id) c
                 ON r.device_id = c.device_id AND r.timestamp_utc = c.ts
               ORDER BY r.device_id"""
        ).fetchall()
    return [{"device_id": r["device_id"], "reading_count": r["reading_count"],
             "latest": row_to_payload(r)} for r in rows]


@app.get("/api/export.csv")
def export_csv(
    device_id: Optional[str] = None,
    since: Optional[datetime] = None,
    until: Optional[datetime] = None,
) -> StreamingResponse:
    """All matching readings, oldest first, as flat CSV for the report."""
    where, params = build_filter(device_id, since, until)

    def generate() -> Iterator[str]:
        buf = io.StringIO()
        writer = csv.writer(buf)
        writer.writerow(CSV_COLUMNS)
        with db() as conn:
            cur = conn.execute(
                f"SELECT {', '.join(CSV_COLUMNS)} FROM readings {where} "
                f"ORDER BY timestamp_utc ASC, id ASC", params)
            for row in cur:
                writer.writerow(list(row))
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
    with db() as conn:
        n = conn.execute("SELECT COUNT(*) FROM readings").fetchone()[0]
    return {"ok": True, "readings": n, "thingspeak_forwarding": bool(THINGSPEAK_WRITE_KEY)}


@app.get("/", include_in_schema=False)
def index() -> FileResponse:
    return FileResponse(STATIC_DIR / "index.html")


app.mount("/static", StaticFiles(directory=STATIC_DIR), name="static")
