#!/usr/bin/env python3
"""Fake AirTrace 32 telemetry so the dashboard can be demoed without hardware.

Simulates one portable node walking the streets around each of the four survey
sites from the dossier (Silk Board, KR Puram, Peenya, Whitefield) and POSTs
readings in the exact section 5 JSON schema to the ingestion API.

Examples (server running on localhost:8000):
    python tools/fake_data.py                       # backfill last 24 h, then exit
    python tools/fake_data.py --live                # backfill, then stream every 5 s
    python tools/fake_data.py --hours 0 --live      # stream only
    python tools/fake_data.py --url http://192.168.1.20:8000 --api-key secret

Uses only the Python standard library. Simulated device ids start with "sim_"
so they are easy to tell apart from real nodes in the CSV export.
"""

from __future__ import annotations

import argparse
import json
import math
import random
import sys
import time
import urllib.error
import urllib.request
from dataclasses import dataclass, field
from datetime import datetime, timedelta, timezone

M_PER_DEG_LAT = 111_320.0
IST = timezone(timedelta(hours=5, minutes=30))


@dataclass
class Site:
    device_id: str
    name: str
    lat: float
    lng: float
    pm25_base: float      # typical PM2.5 at the hotspot centre, µg/m³
    pm10_ratio: float     # PM10 / PM2.5 (road dust pushes this up)
    mq135_base: float     # MQ-135 CO2-equivalent ppm
    traffic: float        # 0..1, how strongly rush hours matter
    radius_m: float = 700.0
    # walker state
    pos: tuple[float, float] = field(default=(0.0, 0.0))
    heading: int = 0      # 0=N, 1=E, 2=S, 3=W
    pm25_smooth: float = 0.0


SITES = [
    Site("sim_silk_board", "Silk Board junction", 12.9177, 77.6238, 118, 1.55, 470, 1.0),
    Site("sim_kr_puram", "KR Puram", 13.0068, 77.6953, 98, 1.60, 440, 0.9),
    Site("sim_peenya", "Peenya industrial area", 13.0329, 77.5196, 132, 1.75, 610, 0.5),
    Site("sim_whitefield", "Whitefield / Hoodi (reference)", 12.9698, 77.7500, 42, 1.45, 330, 0.3),
]


def rush_factor(ts: datetime, traffic: float) -> float:
    """Morning (09:00) and evening (19:00) IST traffic peaks, low at 03:00."""
    h = ts.astimezone(IST)
    hour = h.hour + h.minute / 60
    peak = math.exp(-((hour - 9.0) ** 2) / 3.0) + 0.9 * math.exp(-((hour - 19.0) ** 2) / 4.0)
    night = 0.75 if (hour < 5 or hour > 23) else 1.0
    return night * (1.0 + traffic * 0.55 * peak - 0.15 * (1 - traffic))


def step_walker(s: Site, rng: random.Random, seconds: float) -> None:
    """Walk along a street-like grid: straight lines, occasional 90° turns,
    turning back toward the site centre when straying past radius_m."""
    dist = rng.uniform(0.9, 1.6) * seconds  # walking pace, m
    dy, dx = s.pos
    if math.hypot(dx, dy) > s.radius_m:
        s.heading = (0 if dy < 0 else 2) if abs(dy) > abs(dx) else (1 if dx < 0 else 3)
    elif rng.random() < 0.12:
        s.heading = (s.heading + rng.choice([1, 3])) % 4
    mx, my = [(0, 1), (1, 0), (0, -1), (-1, 0)][s.heading]
    s.pos = (dy + my * dist, dx + mx * dist)


def lat_lng(s: Site, rng: random.Random) -> tuple[float, float]:
    dy, dx = s.pos
    lat = s.lat + dy / M_PER_DEG_LAT
    lng = s.lng + dx / (M_PER_DEG_LAT * math.cos(math.radians(s.lat)))
    # NEO-6M style jitter, ~3 m
    return lat + rng.gauss(0, 3) / M_PER_DEG_LAT, lng + rng.gauss(0, 3) / M_PER_DEG_LAT


def make_reading(s: Site, ts: datetime, rng: random.Random, warmed_up: bool) -> dict:
    dy, dx = s.pos
    # Pollution falls off away from the junction / industrial core.
    closeness = math.exp(-(dx * dx + dy * dy) / (2 * (0.55 * s.radius_m) ** 2))
    target = s.pm25_base * rush_factor(ts, s.traffic) * (0.6 + 0.55 * closeness)
    if rng.random() < 0.03:  # passing bus / truck exhaust plume
        target *= rng.uniform(1.4, 2.0)
    # The node itself applies a 10-sample moving average, so smooth here too.
    s.pm25_smooth = target if s.pm25_smooth == 0 else 0.7 * s.pm25_smooth + 0.3 * target
    pm25 = max(3.0, s.pm25_smooth * rng.uniform(0.9, 1.1))
    pm10 = pm25 * s.pm10_ratio * rng.uniform(0.92, 1.08)
    pm1 = pm25 * rng.uniform(0.62, 0.72)

    local_hour = ts.astimezone(IST).hour + ts.astimezone(IST).minute / 60
    temp = 23.5 + 5.5 * math.sin((local_hour - 9) / 24 * 2 * math.pi) + rng.gauss(0, 0.3)
    humidity = min(98.0, max(25.0, 62 - 2.6 * (temp - 23.5) + rng.gauss(0, 1.5)))
    mq = s.mq135_base * (0.75 + 0.35 * closeness) * rush_factor(ts, s.traffic * 0.6)
    mq *= rng.uniform(0.95, 1.05)

    gps_fix = rng.random() > 0.02  # occasional fix loss under flyovers
    lat, lng = lat_lng(s, rng)
    return {
        "device_id": s.device_id,
        "timestamp_utc": ts.astimezone(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ"),
        "location": {"lat": round(lat, 6), "lng": round(lng, 6), "gps_fix": gps_fix},
        "sensors": {
            "pm1_0_ugm3": round(pm1),
            "pm2_5_ugm3": round(pm25),
            "pm10_ugm3": round(pm10),
            "mq135_ppm": round(mq, 1) if warmed_up else None,
            "temp_c": round(temp, 1),
            "humidity_pct": round(humidity, 1),
        },
        "status": {"mq135_warmed_up": warmed_up, "sample_window": 10},
    }


def init_sites(rng: random.Random, names: str = "all") -> list[Site]:
    """Pick sites (comma list of short names, or "all") and place each walker near its centre."""
    sites = SITES if names == "all" else [
        s for s in SITES if s.device_id.removeprefix("sim_") in names.split(",")]
    for s in sites:
        s.pos = (rng.uniform(-200, 200), rng.uniform(-200, 200))
        s.heading = rng.randrange(4)
        s.pm25_smooth = 0.0
    return sites


def backfill(sites: list[Site], rng: random.Random, start: datetime, end: datetime, step: float):
    """Yield readings for every site from start to end, step seconds apart."""
    ts = start
    while ts <= end:
        for s in sites:
            step_walker(s, rng, step)
            yield make_reading(s, ts, rng, warmed_up=True)
        ts += timedelta(seconds=step)


def post(url: str, payload, api_key: str | None) -> dict:
    req = urllib.request.Request(
        url.rstrip("/") + "/api/readings",
        data=json.dumps(payload).encode(),
        headers={"Content-Type": "application/json", **({"X-API-Key": api_key} if api_key else {})},
        method="POST",
    )
    with urllib.request.urlopen(req, timeout=30) as resp:
        return json.loads(resp.read())


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--url", default="http://127.0.0.1:8000", help="dashboard server base URL")
    ap.add_argument("--api-key", default=None, help="X-API-Key, if the server has AIRTRACE_API_KEY set")
    ap.add_argument("--hours", type=float, default=24, help="hours of history to backfill (0 = none)")
    ap.add_argument("--step", type=float, default=30, help="seconds between backfilled readings")
    ap.add_argument("--live", action="store_true", help="after backfill, keep streaming live readings")
    ap.add_argument("--interval", type=float, default=5, help="seconds between live readings")
    ap.add_argument("--sites", default="all",
                    help="comma list of: silk_board,kr_puram,peenya,whitefield (default all)")
    ap.add_argument("--seed", type=int, default=None, help="random seed for repeatable data")
    args = ap.parse_args()

    rng = random.Random(args.seed)
    sites = init_sites(rng, args.sites)
    if not sites:
        ap.error("no matching sites")

    try:
        if args.hours > 0:
            now = datetime.now(timezone.utc)
            batch: list[dict] = []
            total = 0
            for r in backfill(sites, rng, now - timedelta(hours=args.hours), now, args.step):
                batch.append(r)
                if len(batch) >= 2000:
                    total += post(args.url, batch, args.api_key)["inserted"]
                    batch = []
            if batch:
                total += post(args.url, batch, args.api_key)["inserted"]
            print(f"Backfilled {total} readings over {args.hours:g} h for {len(sites)} sites")

        if args.live:
            print(f"Streaming every {args.interval:g} s to {args.url} (Ctrl+C to stop)")
            started = time.monotonic()
            while True:
                ts = datetime.now(timezone.utc)
                warmed = args.hours > 0 or time.monotonic() - started > 90
                payload = []
                for s in sites:
                    step_walker(s, rng, args.interval)
                    payload.append(make_reading(s, ts, rng, warmed_up=warmed))
                post(args.url, payload, args.api_key)
                print(" | ".join(f"{r['device_id']}: PM2.5 {r['sensors']['pm2_5_ugm3']}" for r in payload))
                time.sleep(args.interval)
    except urllib.error.HTTPError as e:
        print(f"Server rejected data: HTTP {e.code} {e.read().decode(errors='replace')}", file=sys.stderr)
        return 1
    except urllib.error.URLError as e:
        print(f"Could not reach {args.url}: {e.reason}. Is the server running?", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("\nStopped")
    return 0


if __name__ == "__main__":
    sys.exit(main())
