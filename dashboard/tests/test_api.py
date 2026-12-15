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
                "mq135_ppm": 412.5},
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
    assert r["location"] == {**SAMPLE["location"], "source": "gps"}
    assert r["timestamp_utc"] == "2026-12-12T07:15:00Z"
    assert r["via"] == "wifi"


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


def test_heatmap_excludes_unlocated_and_null_values(client):
    client.post("/api/readings", json=[
        SAMPLE,
        # what the firmware sends without a GPS fix
        reading(timestamp_utc="2026-12-12T07:16:00Z",
                location={"lat": None, "lng": None, "gps_fix": False}),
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


def test_firmware_packet_without_fix_or_clock(client):
    """Exactly what the node prints/sends indoors before GPS and NTP."""
    pkt = {"device_id": "ece_aqi_node_01", "timestamp_utc": None,
           "location": {"lat": None, "lng": None, "gps_fix": False},
           "sensors": {"pm1_0_ugm3": None, "pm2_5_ugm3": None, "pm10_ugm3": None,
                       "mq135_ppm": None},
           "status": {"mq135_warmed_up": False, "sample_window": 10, "uptime_ms": 4000}}
    assert client.post("/api/readings", json=pkt).status_code == 201
    r = client.get("/api/readings").json()[0]
    assert r["timestamp_utc"] == r["received_utc"]
    assert r["location"] == {"lat": None, "lng": None, "gps_fix": False, "source": None}
    assert client.get("/api/heatmap").json()["count"] == 0
    assert client.get("/api/devices").json()[0]["reading_count"] == 1


def test_bluetooth_relay_with_laptop_position(client):
    """The dashboard page relays a Bluetooth packet and adds the laptop's position."""
    pkt = reading(location={"lat": 12.97, "lng": 77.59, "gps_fix": False, "source": "laptop"},
                  via="bluetooth")
    assert client.post("/api/readings", json=pkt).status_code == 201
    r = client.get("/api/readings").json()[0]
    assert r["via"] == "bluetooth" and r["location"]["source"] == "laptop"
    assert client.get("/api/heatmap").json()["points"] == [[12.97, 77.59, 115.0]]
    assert client.post("/api/readings", json=reading(via="pigeon")).status_code == 422


def test_removed_metrics_rejected(client):
    assert client.get("/api/heatmap", params={"metric": "temp"}).status_code == 422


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


def test_sheets_reads_by_header_and_refuses_old_layout():
    from server.storage import DATA_COLUMNS, SheetsStore, StorageSetupError
    ws = FakeWorksheet()
    # Columns in another order plus a note column: still read by name.
    header = list(reversed(DATA_COLUMNS)) + ["notes"]
    row = dict(device_id="n1", timestamp_utc="2026-12-12T07:15:00Z", received_utc="x",
               lat=12.9, lng=77.6, gps_fix=1, location_source="gps", pm1_0_ugm3="",
               pm2_5_ugm3=50, pm10_ugm3="", mq135_ppm="", mq135_warmed_up=1,
               sample_window=10, via="wifi")
    ws.values = [header, [row[c] for c in reversed(DATA_COLUMNS)] + ["hello"]]
    store = SheetsStore(ws)
    got = store.rows()
    assert len(got) == 1 and got[0]["pm2_5_ugm3"] == 50.0 and got[0]["lat"] == 12.9
    # Writing into a tab with a different layout is refused with a clear fix.
    with pytest.raises(StorageSetupError, match="GOOGLE_SHEET_TAB"):
        store.insert([{**row, "timestamp_utc": "2026-12-12T08:00:00Z"}])


def test_setup_errors_are_readable_json(monkeypatch):
    """On Vercel, missing or broken Google settings give a JSON reason, never a bare 500."""
    import server.app as app_module
    for var in ("GOOGLE_SHEET_ID", "GOOGLE_SERVICE_ACCOUNT_JSON", "AIRTRACE_API_KEY"):
        monkeypatch.delenv(var, raising=False)
    monkeypatch.setenv("VERCEL", "1")
    importlib.reload(app_module)
    c = TestClient(app_module.app)
    r = c.get("/api/health")
    assert r.status_code == 503 and "GOOGLE_SHEET_ID is not set" in r.json()["detail"]
    assert r.json()["settings_found"]["GOOGLE_SHEET_ID"] is False
    assert c.get("/").status_code == 200  # the page itself still loads

    monkeypatch.setenv("GOOGLE_SHEET_ID", "abc")
    monkeypatch.setenv("GOOGLE_SERVICE_ACCOUNT_JSON", '{"type": "authorized_user"}')
    importlib.reload(app_module)
    r = TestClient(app_module.app).get("/api/health")
    assert r.status_code == 503 and "service account key" in r.json()["detail"]
    assert r.json()["settings_found"] == {
        "GOOGLE_SHEET_ID": True, "GOOGLE_SERVICE_ACCOUNT_JSON": True, "AIRTRACE_API_KEY": False}


def test_unexpected_errors_are_json(monkeypatch):
    import server.app as app_module
    importlib.reload(app_module)

    class Broken:
        kind = "broken"

        def count(self):
            raise OSError("disk on fire")

    app_module._store = Broken()
    r = TestClient(app_module.app, raise_server_exceptions=False).get("/api/health")
    assert r.status_code == 500 and r.json()["detail"] == "OSError: disk on fire"
