"""Where readings are kept.

Two interchangeable stores with the same methods:

- SQLiteStore: a local file. Used on a laptop or any server with a disk.
- SheetsStore: one Google Sheet, one row per reading. Used on Vercel, whose
  filesystem is wiped between requests. Picked when GOOGLE_SHEET_ID is set.

Rows move between the API and a store as flat dicts keyed by COLUMNS.
"""

from __future__ import annotations

import json
import os
import sqlite3
import threading
import time
from contextlib import contextmanager
from datetime import datetime, timezone
from pathlib import Path
from typing import Iterator, Optional

COLUMNS = [
    "id", "device_id", "timestamp_utc", "received_utc", "lat", "lng", "gps_fix",
    "pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm", "temp_c",
    "humidity_pct", "mq135_warmed_up", "sample_window",
]
DATA_COLUMNS = COLUMNS[1:]  # everything a caller supplies; "id" is assigned by the store
FLOAT_COLUMNS = {"lat", "lng", "pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm",
                 "temp_c", "humidity_pct"}
INT_COLUMNS = {"gps_fix", "mq135_warmed_up", "sample_window"}


class StorageSetupError(RuntimeError):
    """Storage settings are missing or wrong. The message says how to fix it."""


def iso(dt: datetime) -> str:
    if dt.tzinfo is None:
        dt = dt.replace(tzinfo=timezone.utc)
    return dt.astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


class Store:
    """Interface. `rows` returns matching rows sorted by timestamp."""

    kind = "base"

    def insert(self, rows: list[dict]) -> int:
        """Add rows, skipping any whose (device_id, timestamp_utc) is already
        stored. Returns how many were added."""
        raise NotImplementedError

    def rows(self, device_id: Optional[str] = None, since: Optional[datetime] = None,
             until: Optional[datetime] = None, gps_only: bool = False,
             not_null: Optional[str] = None, newest_first: bool = False,
             limit: Optional[int] = None) -> list[dict]:
        raise NotImplementedError

    def devices(self) -> list[tuple[dict, int]]:
        """(latest row, reading count) for each device, sorted by device_id."""
        raise NotImplementedError

    def count(self) -> int:
        raise NotImplementedError


# --------------------------------------------------------------------------
# SQLite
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


class SQLiteStore(Store):
    kind = "sqlite"

    def __init__(self, path: Path):
        self.path = Path(path)
        self._ready = False
        self._lock = threading.Lock()

    @contextmanager
    def _conn(self) -> Iterator[sqlite3.Connection]:
        conn = sqlite3.connect(str(self.path), timeout=10)
        conn.row_factory = sqlite3.Row
        try:
            with self._lock:
                if not self._ready:
                    conn.execute("PRAGMA journal_mode=WAL")
                    conn.executescript(SCHEMA)
                    self._ready = True
            yield conn
            conn.commit()
        finally:
            conn.close()

    def insert(self, rows: list[dict]) -> int:
        with self._conn() as conn:
            before = conn.total_changes
            conn.executemany(
                f"INSERT OR IGNORE INTO readings ({', '.join(DATA_COLUMNS)}) "
                f"VALUES ({', '.join('?' * len(DATA_COLUMNS))})",
                [[r[c] for c in DATA_COLUMNS] for r in rows],
            )
            return conn.total_changes - before

    def rows(self, device_id=None, since=None, until=None, gps_only=False,
             not_null=None, newest_first=False, limit=None) -> list[dict]:
        clauses, params = [], []
        if device_id:
            clauses.append("device_id = ?"); params.append(device_id)
        if since:
            clauses.append("timestamp_utc >= ?"); params.append(iso(since))
        if until:
            clauses.append("timestamp_utc <= ?"); params.append(iso(until))
        if gps_only:
            clauses.append("gps_fix = 1")
        if not_null:
            assert not_null in FLOAT_COLUMNS
            clauses.append(f"{not_null} IS NOT NULL")
        where = ("WHERE " + " AND ".join(clauses)) if clauses else ""
        order = "DESC" if newest_first else "ASC"
        sql = f"SELECT * FROM readings {where} ORDER BY timestamp_utc {order}, id {order}"
        if limit:
            sql += " LIMIT ?"; params.append(limit)
        with self._conn() as conn:
            return [dict(r) for r in conn.execute(sql, params)]

    def devices(self) -> list[tuple[dict, int]]:
        with self._conn() as conn:
            rows = conn.execute(
                """SELECT r.*, c.n AS reading_count FROM readings r
                   JOIN (SELECT device_id, MAX(timestamp_utc) AS ts, COUNT(*) AS n
                         FROM readings GROUP BY device_id) c
                     ON r.device_id = c.device_id AND r.timestamp_utc = c.ts
                   ORDER BY r.device_id"""
            ).fetchall()
        return [({k: r[k] for k in COLUMNS}, r["reading_count"]) for r in rows]

    def count(self) -> int:
        with self._conn() as conn:
            return conn.execute("SELECT COUNT(*) FROM readings").fetchone()[0]


# --------------------------------------------------------------------------
# Google Sheets
# --------------------------------------------------------------------------

class SheetsStore(Store):
    """Readings as rows in one worksheet, header in row 1.

    Google allows a service account 60 reads and 60 writes a minute, so the
    whole sheet is read at most once every CACHE_SECONDS per running instance
    and filtered in Python. Fine for a few nodes and a semester of data
    (a Sheet holds 10 million cells, roughly 700,000 readings).
    """

    kind = "google_sheets"
    CACHE_SECONDS = 10.0

    def __init__(self, worksheet):
        self.ws = worksheet
        self._lock = threading.Lock()
        self._cache: Optional[list[dict]] = None
        self._cache_at = 0.0
        self._has_header = False

    @classmethod
    def from_env(cls) -> "SheetsStore":
        import gspread  # only needed when Sheets is used

        raw = os.environ.get("GOOGLE_SERVICE_ACCOUNT_JSON")
        if not raw:
            raise StorageSetupError(
                "GOOGLE_SHEET_ID is set but GOOGLE_SERVICE_ACCOUNT_JSON is missing. "
                "Paste the whole service account key file into that environment variable.")
        try:
            info = json.loads(raw)
        except json.JSONDecodeError:
            raise StorageSetupError(
                "GOOGLE_SERVICE_ACCOUNT_JSON is not valid JSON. Paste the entire key file, "
                "from the first { to the last }.") from None
        email = info.get("client_email", "the service account")
        sheet_id = os.environ["GOOGLE_SHEET_ID"].strip()
        try:
            client = gspread.service_account_from_dict(
                info, scopes=["https://www.googleapis.com/auth/spreadsheets"])
            book = client.open_by_key(sheet_id)
        except (PermissionError, gspread.SpreadsheetNotFound):
            raise StorageSetupError(
                f"Can't open Google Sheet {sheet_id}. Check GOOGLE_SHEET_ID (the long id in "
                f"the Sheet's URL) and share the Sheet with {email} as Editor.") from None
        except gspread.exceptions.APIError as e:
            raise StorageSetupError(
                f"Google Sheets API error: {e}. If it says the API is disabled, enable "
                "'Google Sheets API' in the Google Cloud project that owns the key.") from None
        title = os.environ.get("GOOGLE_SHEET_TAB", "readings")
        try:
            ws = book.worksheet(title)
        except gspread.WorksheetNotFound:
            ws = book.add_worksheet(title=title, rows=1000, cols=len(DATA_COLUMNS))
        return cls(ws)

    # -- reading ----------------------------------------------------------

    @staticmethod
    def _parse(values: list, row_number: int) -> Optional[dict]:
        values = list(values) + [""] * (len(DATA_COLUMNS) - len(values))
        row: dict = {"id": row_number - 1}
        for col, v in zip(DATA_COLUMNS, values):
            if v == "" or v is None:
                row[col] = None
            elif col in FLOAT_COLUMNS:
                row[col] = float(v)
            elif col in INT_COLUMNS:
                row[col] = int(float(v)) if not isinstance(v, bool) else int(v)
            else:
                row[col] = str(v)
        if not row["device_id"] or not row["timestamp_utc"] or row["lat"] is None or row["lng"] is None:
            return None  # blank or hand-edited row
        return row

    def _load(self, force: bool = False) -> list[dict]:
        with self._lock:
            if force or self._cache is None or time.monotonic() - self._cache_at > self.CACHE_SECONDS:
                values = self.ws.get_all_values(value_render_option="UNFORMATTED_VALUE")
                rows, seen = [], set()
                for i, v in enumerate(values[1:], start=2):  # row 1 is the header
                    r = self._parse(v, i)
                    if r is None:
                        continue
                    key = (r["device_id"], r["timestamp_utc"])
                    if key in seen:  # two requests raced; keep the first copy
                        continue
                    seen.add(key)
                    rows.append(r)
                self._cache, self._cache_at = rows, time.monotonic()
                self._has_header = bool(values) and values[0][:1] == ["device_id"]
            return self._cache

    # -- writing ----------------------------------------------------------

    def insert(self, rows: list[dict]) -> int:
        # Checked against the cached copy (at most CACHE_SECONDS old) to save a
        # Google read per POST. A duplicate that slips past, e.g. from two
        # instances at once, is dropped again when the sheet is read back.
        existing = self._load()
        with self._lock:
            seen = {(r["device_id"], r["timestamp_utc"]) for r in existing}
            new = []
            for r in rows:
                key = (r["device_id"], r["timestamp_utc"])
                if key not in seen:
                    seen.add(key)
                    new.append(r)
            if not new:
                return 0
            if not self._has_header:
                self.ws.update([DATA_COLUMNS], "A1", value_input_option="RAW")
                self._has_header = True
            self.ws.append_rows(
                [["" if r[c] is None else r[c] for c in DATA_COLUMNS] for r in new],
                value_input_option="RAW", table_range="A1",
            )
            next_id = (existing[-1]["id"] + 1) if existing else 1
            for i, r in enumerate(new):
                self._cache.append({"id": next_id + i, **{c: r[c] for c in DATA_COLUMNS}})
            return len(new)

    # -- queries ----------------------------------------------------------

    def rows(self, device_id=None, since=None, until=None, gps_only=False,
             not_null=None, newest_first=False, limit=None) -> list[dict]:
        lo = iso(since) if since else None
        hi = iso(until) if until else None
        out = [
            r for r in self._load()
            if (not device_id or r["device_id"] == device_id)
            and (lo is None or r["timestamp_utc"] >= lo)
            and (hi is None or r["timestamp_utc"] <= hi)
            and (not gps_only or r["gps_fix"] == 1)
            and (not not_null or r[not_null] is not None)
        ]
        out.sort(key=lambda r: (r["timestamp_utc"], r["id"]), reverse=newest_first)
        return out[:limit] if limit else out

    def devices(self) -> list[tuple[dict, int]]:
        latest: dict[str, dict] = {}
        counts: dict[str, int] = {}
        for r in self._load():
            d = r["device_id"]
            counts[d] = counts.get(d, 0) + 1
            if d not in latest or r["timestamp_utc"] > latest[d]["timestamp_utc"]:
                latest[d] = r
        return [(latest[d], counts[d]) for d in sorted(latest)]

    def count(self) -> int:
        return len(self._load())


def store_from_env(default_db: Path) -> Store:
    if os.environ.get("GOOGLE_SHEET_ID"):
        return SheetsStore.from_env()
    return SQLiteStore(Path(os.environ.get("AIRTRACE_DB", default_db)))
