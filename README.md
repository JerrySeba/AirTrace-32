# AirTrace 32

Portable ESP32 air quality node for hyper-local pollution heatmaps of
Bengaluru hotspots (SDG 9 community project).

- [`dashboard/`](dashboard/README.md): Phase 2 ingestion API (FastAPI, storing to
  SQLite locally or a Google Sheet on Vercel), Leaflet heatmap with CSV export,
  and a fake-data generator for demos without hardware.
  To put it online, see [dashboard/DEPLOY_VERCEL.md](dashboard/DEPLOY_VERCEL.md).
