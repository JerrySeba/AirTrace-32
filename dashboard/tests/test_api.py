import csv
import io
import importlib

import pytest
from fastapi.testclient import TestClient

SAMPLE = {
    "device_id": "ece_aqi_node_01",
    "timestamp_utc": "2026-12-12T07:15:00Z",
    "location": {"lat": 12.9177, "lng": 77.6238, "gps_fix": True},
    "sensors": {"pm1_0_ugm3": 78, "pm2_5_ugm3": 115, "pm10_ugm3": 164,
                "mq135_ppm": 412.5, "temp_c": 24.6, "humidity_pct": 62.1},
    "status": {"mq135_warmed_up": True, "sample_window": 10},
}


class FakeWorksheet:
    """Stands in for a gspread Worksheet: a list of rows, header first."""

    def __init__(self):
        self.values = []
        self.reads = 0

    def get_all_values(self, value_render_option=None):
        self.reads += 1
        return [list(r) for r in self.values]

    def update(self, values, range_name, value_input_option=None):
        assert range_name == "A1"
        if self.values:
            self.values[0] = list(values[0])
        else:
            self.values.append(list(values[0]))

    def append_rows(self, values, value_input_option=None, table_range=None):
        assert value_input_option == "RAW"
        self.values.extend(list(r) for r in values)


@pytest.fixture(params=["sqlite", "sheets"])
def client(request, tmp_path, monkeypatch):
    monkeypatch.setenv("AIRTRACE_DB", str(tmp_path / "test.db"))
    for var in ("AIRTRACE_API_KEY", "THINGSPEAK_WRITE_KEY", "GOOGLE_SHEET_ID"):
        monkeypatch.delenv(var, raising=False)
    import server.app as app_module
    importlib.reload(app_module)
    if request.param == "sheets":
        from server.storage import SheetsStore
        app_module._store = SheetsStore(FakeWorksheet())
    return TestClient(app_module.app)


def reading(**over):
    r = {**SAMPLE, **over}
    return r


def test_ingest_dossier_example_and_read_back(client):
    res = client.post("/api/readings", json=SAMPLE)
    assert res.status_code == 201
    assert res.json() == {"received": 1, "inserted": 1, "duplicates": 0}
    rows = client.get("/api/readings").json()
    assert len(rows) == 1
    r = rows[0]
    assert r["sensors"] == SAMPLE["sensors"]
    assert r["location"] == SAMPLE["location"]
    assert r["timestamp_utc"] == "2026-12-12T07:15:00Z"


def test_batch_flush_skips_duplicates(client):
    client.post("/api/readings", json=SAMPLE)
    batch = [SAMPLE, reading(timestamp_utc="2026-12-12T07:15:30Z")]
    res = client.post("/api/readings", json=batch).json()
    assert res == {"received": 2, "inserted": 1, "duplicates": 1}


def test_timezone_offsets_normalised_to_utc(client):
    client.post("/api/readings", json=reading(timestamp_utc="2026-12-12T12:45:00+05:30"))
    assert client.get("/api/readings").json()[0]["timestamp_utc"] == "2026-12-12T07:15:00Z"


def test_rejects_bad_payload(client):
    bad = reading(location={"lat": 200, "lng": 77.6, "gps_fix": True})
    assert client.post("/api/readings", json=bad).status_code == 422
    missing = {k: v for k, v in SAMPLE.items() if k != "device_id"}
    assert client.post("/api/readings", json=missing).status_code == 422


def test_heatmap_excludes_no_fix_and_null_values(client):
    client.post("/api/readings", json=[
        SAMPLE,
        reading(timestamp_utc="2026-12-12T07:16:00Z",
                location={"lat": 12.9, "lng": 77.6, "gps_fix": False}),
        reading(timestamp_utc="2026-12-12T07:17:00Z",
                sensors={**SAMPLE["sensors"], "mq135_ppm": None}),
    ])
    pm = client.get("/api/heatmap", params={"metric": "pm2_5"}).json()
    assert pm["count"] == 2
    mq = client.get("/api/heatmap", params={"metric": "mq135"}).json()
    assert mq["points"] == [[12.9177, 77.6238, 412.5]]
    assert client.get("/api/heatmap", params={"metric": "nope"}).status_code == 422


def test_filters_and_devices(client):
    client.post("/api/readings", json=[
        SAMPLE,
        reading(timestamp_utc="2026-12-12T08:00:00Z"),
        reading(device_id="node_02", timestamp_utc="2026-12-12T09:00:00Z"),
    ])
    since = client.get("/api/readings", params={"since": "2026-12-12T07:30:00Z"}).json()
    assert len(since) == 2
    one = client.get("/api/readings", params={"device_id": "node_02"}).json()
    assert [r["device_id"] for r in one] == ["node_02"]
    devs = client.get("/api/devices").json()
    assert [(d["device_id"], d["reading_count"]) for d in devs] == [("ece_aqi_node_01", 2), ("node_02", 1)]
    assert devs[0]["latest"]["timestamp_utc"] == "2026-12-12T08:00:00Z"


def test_csv_export(client):
    client.post("/api/readings", json=[SAMPLE, reading(device_id="node_02")])
    res = client.get("/api/export.csv", params={"device_id": "ece_aqi_node_01"})
    assert res.status_code == 200
    assert res.headers["content-type"].startswith("text/csv")
    assert "attachment" in res.headers["content-disposition"]
    rows = list(csv.DictReader(io.StringIO(res.text)))
    assert len(rows) == 1
    assert rows[0]["pm2_5_ugm3"] == "115.0"
    assert rows[0]["lat"] == "12.9177"


def test_api_key(client, monkeypatch):
    import server.app as app_module
    monkeypatch.setattr(app_module, "API_KEY", "secret")
    assert client.post("/api/readings", json=SAMPLE).status_code == 401
    ok = client.post("/api/readings", json=SAMPLE, headers={"X-API-Key": "secret"})
    assert ok.status_code == 201


def test_dashboard_page_served(client):
    res = client.get("/")
    assert res.status_code == 200
    assert "app.js" in res.text
    assert client.get("/static/vendor/leaflet/leaflet.js").status_code == 200


def test_sheets_layout_and_hand_edits(tmp_path, monkeypatch):
    """Header goes in row 1, values stay typed, and junk rows are ignored."""
    import server.app as app_module
    from server.storage import DATA_COLUMNS, SheetsStore
    importlib.reload(app_module)
    ws = FakeWorksheet()
    app_module._store = SheetsStore(ws)
    c = TestClient(app_module.app)
    c.post("/api/readings", json=SAMPLE)
    assert ws.values[0] == DATA_COLUMNS
    row = dict(zip(DATA_COLUMNS, ws.values[1]))
    assert row["timestamp_utc"] == "2026-12-12T07:15:00Z" and row["pm2_5_ugm3"] == 115
    ws.values.append(["", "", "", "", ""])                # blank row someone typed into
    ws.values.append(list(ws.values[1]))                  # duplicate from a race
    app_module._store._cache = None
    assert c.get("/api/health").json() == {
        "ok": True, "storage": "google_sheets", "readings": 1, "thingspeak_forwarding": False}
    # Reads are cached, so a refreshing dashboard doesn't burn the Google quota.
    before = ws.reads
    for _ in range(5):
        c.get("/api/heatmap")
        c.get("/api/devices")
    assert ws.reads == before
