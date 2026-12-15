"""Where readings are kept.

Google Sheets is the project's database. Two stores share one interface:

- SheetsStore: one Google Sheet, one row per reading. Used whenever
  GOOGLE_SHEET_ID is set, which is always the case on Vercel.
- SQLiteStore: a local file, only for trying things out on a laptop without
  Google credentials, and for the tests.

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
    "location_source", "pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm",
    "mq135_warmed_up", "sample_window", "via",
]
DATA_COLUMNS = COLUMNS[1:]  # everything a caller supplies; "id" is assigned by the store
FLOAT_COLUMNS = {"lat", "lng", "pm1_0_ugm3", "pm2_5_ugm3", "pm10_ugm3", "mq135_ppm"}
INT_COLUMNS = {"gps_fix", "mq135_warmed_up", "sample_window"}
# location_source: "gps" (the node's own fix), "laptop" (the browser that relayed
# the reading over Bluetooth/USB filled in its own position) or "" (no position).
# via: how the reading reached the server: "wifi", "bluetooth" or "usb".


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
             until: Optional[datetime] = None, located_only: bool = False,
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
    lat             REAL,
    lng             REAL,
    gps_fix         INTEGER NOT NULL,
    location_source TEXT,
    pm1_0_ugm3      REAL,
    pm2_5_ugm3      REAL,
    pm10_ugm3       REAL,
    mq135_ppm       REAL,
    mq135_warmed_up INTEGER NOT NULL,
    sample_window   INTEGER NOT NULL,
    via             TEXT,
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

    def rows(self, device_id=None, since=None, until=None, located_only=False,
             not_null=None, newest_first=False, limit=None) -> list[dict]:
        clauses, params = [], []
        if device_id:
            clauses.append("device_id = ?"); params.append(device_id)
        if since:
            clauses.append("timestamp_utc >= ?"); params.append(iso(since))
        if until:
            clauses.append("timestamp_utc <= ?"); params.append(iso(until))
        if located_only:
            clauses.append("lat IS NOT NULL AND lng IS NOT NULL")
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
        self._header: list[str] = []
        self._data_rows = 0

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
        if isinstance(info, str):  # pasted with extra quotes around it
            try:
                info = json.loads(info)
            except json.JSONDecodeError:
                pass
        if not isinstance(info, dict) or info.get("type") != "service_account" \
                or not info.get("private_key") or not info.get("client_email"):
            raise StorageSetupError(
                "GOOGLE_SERVICE_ACCOUNT_JSON doesn't look like a service account key. It must be "
                "the whole JSON key file from Google Cloud (IAM > Service accounts > Keys > "
                "Add key > JSON), with \"type\": \"service_account\", private_key and client_email.")
        if "\\n" in info["private_key"]:  # newlines escaped twice while pasting
            info["private_key"] = info["private_key"].replace("\\n", "\n")
        email = info["client_email"]
        sheet_id = os.environ["GOOGLE_SHEET_ID"].strip()
        try:
            client = gspread.service_account_from_dict(
                info, scopes=["https://www.googleapis.com/auth/spreadsheets"])
        except Exception as e:
            raise StorageSetupError(
                f"Google rejected the key in GOOGLE_SERVICE_ACCOUNT_JSON ({type(e).__name__}: {e}). "
                "Paste the whole key file again, unchanged.") from None
        try:
            book = client.open_by_key(sheet_id)
        except (PermissionError, gspread.SpreadsheetNotFound):
            raise StorageSetupError(
                f"Can't open Google Sheet {sheet_id}. Check GOOGLE_SHEET_ID (the long id in "
                f"the Sheet's URL) and share the Sheet with {email} as Editor.") from None
        except gspread.exceptions.APIError as e:
            raise StorageSetupError(
                f"Google Sheets API error: {e}. If it says the API is disabled, enable "
                "'Google Sheets API' in the Google Cloud project that owns the key.") from None
        except Exception as e:  # e.g. google.auth RefreshError: key deleted or revoked
            raise StorageSetupError(
                f"Couldn't sign in to Google with the service account key ({type(e).__name__}: {e}). "
                "If the key was deleted or the message says invalid_grant, make a new JSON key, "
                "paste it into GOOGLE_SERVICE_ACCOUNT_JSON and redeploy.") from None
        title = os.environ.get("GOOGLE_SHEET_TAB", "readings")
        try:
            ws = book.worksheet(title)
        except gspread.WorksheetNotFound:
            ws = book.add_worksheet(title=title, rows=1000, cols=len(DATA_COLUMNS))
        except gspread.exceptions.APIError as e:
            raise StorageSetupError(f"Google Sheets API error while opening tab '{title}': {e}") from None
        return cls(ws)

    # -- reading ----------------------------------------------------------

    @staticmethod
    def _parse(values: list, header: list[str], row_number: int) -> Optional[dict]:
        """One sheet row -> dict, matching cells to columns by the header names,
        so a column someone added by hand on the right is simply ignored."""
        cells = dict(zip(header, values))
        row: dict = {"id": row_number - 1}
        for col in DATA_COLUMNS:
            v = cells.get(col, "")
            try:
                if v == "" or v is None:
                    row[col] = None
                elif col in FLOAT_COLUMNS:
                    row[col] = float(v)
                elif col in INT_COLUMNS:
                    row[col] = int(v) if isinstance(v, bool) else int(float(v))
                else:
                    row[col] = str(v)
            except (TypeError, ValueError):
                row[col] = None  # a cell someone typed text into
        if not row["device_id"] or not row["timestamp_utc"]:
            return None  # blank or hand-edited row
        for col in ("gps_fix", "mq135_warmed_up"):
            row[col] = row[col] or 0
        row["sample_window"] = row["sample_window"] or 1
        return row

    def _load(self, force: bool = False) -> list[dict]:
        with self._lock:
            if force or self._cache is None or time.monotonic() - self._cache_at > self.CACHE_SECONDS:
                values = self.ws.get_all_values(value_render_option="UNFORMATTED_VALUE")
                header = [str(h).strip() for h in values[0]] if values else []
                rows, seen = [], set()
                if "device_id" in header:
                    for i, v in enumerate(values[1:], start=2):  # row 1 is the header
                        r = self._parse(v, header, i)
                        if r is None:
                            continue
                        key = (r["device_id"], r["timestamp_utc"])
                        if key in seen:  # two requests raced; keep the first copy
                            continue
                        seen.add(key)
                        rows.append(r)
                self._cache, self._cache_at = rows, time.monotonic()
                self._header = header
                self._data_rows = max(len(values) - 1, 0)
            return self._cache

    # -- writing ----------------------------------------------------------

    def _check_header(self) -> None:
        """Write the header into an empty sheet; refuse a sheet laid out differently."""
        if self._header[:len(DATA_COLUMNS)] == DATA_COLUMNS:
            return
        if self._data_rows == 0 and not any(self._header):
            self.ws.update([DATA_COLUMNS], "A1", value_input_option="RAW")
            self._header = list(DATA_COLUMNS)
            return
        tab = getattr(self.ws, "title", "readings")
        raise StorageSetupError(
            f"The '{tab}' tab of the Google Sheet already holds other data or an older "
            "column layout. Clear that tab, or set GOOGLE_SHEET_TAB to a new tab name "
            "(for example readings_v2) and redeploy; the tab is created for you.")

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
            self._check_header()
            self.ws.append_rows(
                [["" if r[c] is None else r[c] for c in DATA_COLUMNS] for r in new],
                value_input_option="RAW", table_range="A1",
            )
            self._data_rows += len(new)
            next_id = (existing[-1]["id"] + 1) if existing else 1
            for i, r in enumerate(new):
                self._cache.append({"id": next_id + i, **{c: r[c] for c in DATA_COLUMNS}})
            return len(new)

    # -- queries ----------------------------------------------------------

    def rows(self, device_id=None, since=None, until=None, located_only=False,
             not_null=None, newest_first=False, limit=None) -> list[dict]:
        lo = iso(since) if since else None
        hi = iso(until) if until else None
        out = [
            r for r in self._load()
            if (not device_id or r["device_id"] == device_id)
            and (lo is None or r["timestamp_utc"] >= lo)
            and (hi is None or r["timestamp_utc"] <= hi)
            and (not located_only or (r["lat"] is not None and r["lng"] is not None))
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
    if os.environ.get("VERCEL"):
        # Vercel's disk is read-only and wiped often, so SQLite can't work there.
        raise StorageSetupError(
            "GOOGLE_SHEET_ID is not set for this deployment. In Vercel open Settings > "
            "Environment Variables, add GOOGLE_SHEET_ID and GOOGLE_SERVICE_ACCOUNT_JSON for "
            "Production, then Deployments > ... > Redeploy.")
    return SQLiteStore(Path(os.environ.get("AIRTRACE_DB", default_db)))
