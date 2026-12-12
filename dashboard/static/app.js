// AirTrace 32 dashboard: Leaflet value heatmap + latest-reading cards + CSV export.
(() => {
  "use strict";

  // CPCB National AQI sub-index bands (24-hour standard). Upper bound of each band.
  const NAQI_COLORS = ["#009865", "#a3c853", "#f5d800", "#f29c33", "#e93f33", "#af2d24"];
  const NAQI_NAMES = ["Good", "Satisfactory", "Moderate", "Poor", "Very poor", "Severe"];
  const NAQI_INK = ["#fff", "#1d2330", "#1d2330", "#1d2330", "#fff", "#fff"];

  // label, unit, payload key, band upper bounds (null = no official bands), heat scale max
  const METRICS = {
    pm2_5:    { label: "PM2.5", unit: "µg/m³", key: "pm2_5_ugm3", bands: [30, 60, 90, 120, 250], max: 250 },
    pm10:     { label: "PM10",  unit: "µg/m³", key: "pm10_ugm3",  bands: [50, 100, 250, 350, 430], max: 430 },
    pm1_0:    { label: "PM1.0", unit: "µg/m³", key: "pm1_0_ugm3", bands: null, max: 200 },
    mq135:    { label: "MQ-135", unit: "ppm",  key: "mq135_ppm",  bands: null, max: 800 },
    temp:     { label: "Temp",  unit: "°C",    key: "temp_c",      bands: null, max: 45 },
    humidity: { label: "Humidity", unit: "%",  key: "humidity_pct", bands: null, max: 100 },
  };
  // Blue → yellow → red ramp for metrics without official bands (matches the CSS legend).
  const CONTINUOUS_STOPS = [[0, [44, 123, 182]], [0.25, [171, 217, 233]], [0.5, [255, 255, 191]], [0.75, [253, 174, 97]], [1, [215, 25, 28]]];
  const CELL_DEG = 0.0003; // ~33 m grid used to average readings before drawing
  const REFRESH_MS = 15000;

  const $ = (id) => document.getElementById(id);
  const els = {
    metric: $("metric"), window: $("window"), device: $("device"), points: $("points"),
    live: $("live"), csv: $("csv"), cards: $("cards"), status: $("status"), legend: $("legend"),
  };

  // ---------------------------------------------------------------- map
  const map = L.map("map", { zoomControl: true }).setView([12.975, 77.63], 12);
  L.tileLayer("https://tile.openstreetmap.org/{z}/{x}/{y}.png", {
    maxZoom: 19,
    attribution: '&copy; <a href="https://www.openstreetmap.org/copyright">OpenStreetMap</a> contributors',
  }).addTo(map);

  const pointLayer = L.layerGroup();
  let firstFit = true;

  // ---------------------------------------------------------------- helpers
  function bandIndex(metric, v) {
    const b = METRICS[metric].bands;
    if (!b || v == null) return -1;
    for (let i = 0; i < b.length; i++) if (v <= b[i]) return i;
    return b.length;
  }

  const hexRGB = (h) => [1, 3, 5].map((i) => parseInt(h.slice(i, i + 2), 16));
  const NAQI_RGB = NAQI_COLORS.map(hexRGB);

  function valueRGB(metric, v) {
    const i = bandIndex(metric, v);
    if (i >= 0) return NAQI_RGB[i];
    const t = Math.max(0, Math.min(1, v / METRICS[metric].max));
    const stops = CONTINUOUS_STOPS;
    for (let k = 1; k < stops.length; k++) {
      if (t <= stops[k][0]) {
        const [t0, a] = stops[k - 1], [t1, b] = stops[k];
        const f = (t - t0) / (t1 - t0);
        return a.map((x, j) => Math.round(x + (b[j] - x) * f));
      }
    }
    return stops[stops.length - 1][1];
  }
  const valueColor = (metric, v) => `rgb(${valueRGB(metric, v).join(",")})`;

  function fmt(v, digits = 0) {
    return v == null ? "–" : Number(v).toFixed(digits);
  }

  function ago(iso) {
    const s = Math.round((Date.now() - new Date(iso).getTime()) / 1000);
    if (s < 60) return `${Math.max(s, 0)} s ago`;
    if (s < 3600) return `${Math.round(s / 60)} min ago`;
    if (s < 86400) return `${Math.round(s / 3600)} h ago`;
    return `${Math.round(s / 86400)} d ago`;
  }

  function filterParams() {
    const p = new URLSearchParams();
    const hours = Number(els.window.value);
    if (hours > 0) p.set("since", new Date(Date.now() - hours * 3600e3).toISOString());
    if (els.device.value) p.set("device_id", els.device.value);
    return p;
  }

  // Average readings into small grid cells so the heatmap shows typical
  // pollution levels rather than "where the node spent the most time".
  function binPoints(points, cellDeg = CELL_DEG) {
    const cells = new Map();
    for (const [lat, lng, v] of points) {
      const k = `${Math.round(lat / cellDeg)}:${Math.round(lng / cellDeg)}`;
      const c = cells.get(k) || { lat: 0, lng: 0, v: 0, n: 0 };
      c.lat += lat; c.lng += lng; c.v += v; c.n += 1;
      cells.set(k, c);
    }
    return [...cells.values()].map((c) => [c.lat / c.n, c.lng / c.n, c.v / c.n, c.n]);
  }

  // ---------------------------------------------------------------- legend
  function renderLegend() {
    const metric = els.metric.value;
    const m = METRICS[metric];
    let html = `<div class="title">${m.label} (${m.unit})</div>`;
    if (m.bands) {
      let lo = 0;
      m.bands.forEach((hi, i) => {
        html += `<div class="row"><span class="sw" style="background:${NAQI_COLORS[i]}"></span>${NAQI_NAMES[i]} · ${lo}–${hi}</div>`;
        lo = hi + 1;
      });
      html += `<div class="row"><span class="sw" style="background:${NAQI_COLORS[5]}"></span>${NAQI_NAMES[5]} · &gt;${m.bands[4]}</div>`;
      html += `<div class="ends"><span>CPCB National AQI bands</span></div>`;
    } else {
      html += `<div class="grad"></div><div class="ends"><span>0</span><span>${m.max}+</span></div>`;
      if (metric === "mq135") html += `<div class="ends"><span>Relative gas level, no official bands</span></div>`;
    }
    els.legend.innerHTML = html;
  }

  // ---------------------------------------------------------------- cards
  function renderCards(devices) {
    const metric = els.metric.value;
    if (!devices.length) {
      els.cards.innerHTML = '<p class="empty">No readings yet. Start the fake-data generator or power on a node.</p>';
      return;
    }
    // Keep the device dropdown in sync.
    const current = els.device.value;
    els.device.innerHTML = '<option value="">All devices</option>' +
      devices.map((d) => `<option value="${d.device_id}">${d.device_id}</option>`).join("");
    els.device.value = current;

    const headline = METRICS[metric].bands ? metric : "pm2_5";
    const hm = METRICS[headline];
    els.cards.innerHTML = "";
    for (const d of devices) {
      const r = d.latest, s = r.sensors;
      const v = s[hm.key];
      const bi = bandIndex(headline, v);
      const card = document.createElement("div");
      card.className = "card";
      card.style.setProperty("--band", bi >= 0 ? NAQI_COLORS[bi] : "#999");
      card.style.setProperty("--band-ink", bi >= 0 ? NAQI_INK[bi] : "#fff");
      const warns = [];
      if (!r.location.gps_fix) warns.push("No GPS fix, kept off the map");
      if (!r.status.mq135_warmed_up) warns.push("MQ-135 still warming up");
      card.innerHTML = `
        <div class="top"><span class="name">${d.device_id}</span><span class="ago">${ago(r.timestamp_utc)}</span></div>
        <div class="big">${fmt(v)} <small>${hm.label} ${hm.unit}</small></div>
        ${bi >= 0 ? `<span class="band">${NAQI_NAMES[bi]}</span>` : ""}
        <div class="grid">
          <div>PM1.0<b>${fmt(s.pm1_0_ugm3)}</b></div>
          <div>PM10<b>${fmt(s.pm10_ugm3)}</b></div>
          <div>MQ-135<b>${fmt(s.mq135_ppm)}</b></div>
          <div>Temp<b>${fmt(s.temp_c, 1)} °C</b></div>
          <div>Humidity<b>${fmt(s.humidity_pct)} %</b></div>
          <div>Readings<b>${d.reading_count}</b></div>
        </div>
        ${warns.length ? `<div class="warn">${warns.join(" · ")}</div>` : ""}`;
      card.addEventListener("click", () => {
        if (r.location.gps_fix) map.flyTo([r.location.lat, r.location.lng], 16);
      });
      els.cards.appendChild(card);
    }
  }

  // ---------------------------------------------------------------- heatmap
  // Value surface: each pixel block is coloured by the distance-weighted
  // average of nearby readings, and fades out where there is no data.
  // (leaflet.heat colours by point density, so a well-walked clean street
  // would look as red as a junction; this layer shows the actual levels.)
  const BLOCK = 4;            // px per drawn block
  const SIGMA_M = 35;         // spatial smoothing in metres
  const MIN_SIGMA_PX = 9;     // keep blobs visible when zoomed out
  let surfaceCells = [];
  let surfaceMetric = "pm2_5";

  const ValueSurface = L.GridLayer.extend({
    createTile(coords) {
      const tile = document.createElement("canvas");
      const size = this.getTileSize();
      tile.width = size.x; tile.height = size.y;
      const z = coords.z;
      const mPerPx = 40075016.686 * Math.cos(12.97 * Math.PI / 180) / (256 * Math.pow(2, z));
      const sigma = Math.max(MIN_SIGMA_PX, SIGMA_M / mPerPx);
      const reach = sigma * 3;
      const ox = coords.x * size.x, oy = coords.y * size.y;
      const local = [];
      for (const c of surfaceCells) {
        const p = map.project([c[0], c[1]], z);
        const x = p.x - ox, y = p.y - oy;
        if (x > -reach && x < size.x + reach && y > -reach && y < size.y + reach) local.push([x, y, c[2]]);
      }
      if (!local.length) return tile;
      // Compute a coarse grid, then let the browser scale it up smoothly.
      const gw = Math.ceil(size.x / BLOCK), gh = Math.ceil(size.y / BLOCK);
      const img = new ImageData(gw, gh);
      const inv2s2 = 1 / (2 * sigma * sigma), reach2 = reach * reach;
      for (let gy = 0; gy < gh; gy++) {
        for (let gx = 0; gx < gw; gx++) {
          const cx = (gx + 0.5) * BLOCK, cy = (gy + 0.5) * BLOCK;
          let sw = 0, sv = 0;
          for (const [x, y, v] of local) {
            const d2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
            if (d2 > reach2) continue;
            const w = Math.exp(-d2 * inv2s2);
            sw += w; sv += w * v;
          }
          if (sw < 0.05) continue;
          const [r, g, b] = valueRGB(surfaceMetric, sv / sw);
          const o = (gy * gw + gx) * 4;
          img.data[o] = r; img.data[o + 1] = g; img.data[o + 2] = b;
          img.data[o + 3] = Math.round(255 * Math.min(0.8, sw * 1.2));
        }
      }
      const small = document.createElement("canvas");
      small.width = gw; small.height = gh;
      small.getContext("2d").putImageData(img, 0, 0);
      const ctx = tile.getContext("2d");
      ctx.imageSmoothingEnabled = true;
      ctx.imageSmoothingQuality = "high";
      ctx.drawImage(small, 0, 0, size.x, size.y);
      return tile;
    },
  });
  const surface = new ValueSurface({ updateWhenZooming: false, zIndex: 5 }).addTo(map);
  let lastSignature = "";

  function renderHeat(points) {
    const metric = els.metric.value;
    const m = METRICS[metric];
    const cells = binPoints(points);
    const sig = `${metric}|${points.length}|${points[0] || ""}`;
    if (sig !== lastSignature) {
      lastSignature = sig;
      surfaceMetric = metric;
      surfaceCells = cells;
      surface.redraw();
    }

    pointLayer.clearLayers();
    if (els.points.checked) {
      for (const [lat, lng, v, n] of cells) {
        L.circleMarker([lat, lng], {
          radius: 5, weight: 1, color: "#333", fillColor: valueColor(metric, v), fillOpacity: 0.9,
        }).bindPopup(`<b>${m.label}: ${fmt(v, 1)} ${m.unit}</b><br>Average of ${n} reading${n > 1 ? "s" : ""}<br>${lat.toFixed(5)}, ${lng.toFixed(5)}`)
          .addTo(pointLayer);
      }
      pointLayer.addTo(map);
    } else {
      map.removeLayer(pointLayer);
    }

    if (firstFit && points.length) {
      map.fitBounds(L.latLngBounds(points.map((p) => [p[0], p[1]])).pad(0.15));
      firstFit = false;
    }
  }

  // ---------------------------------------------------------------- refresh
  let refreshing = false;
  async function refresh() {
    if (refreshing) return;
    refreshing = true;
    try {
      const p = filterParams();
      els.csv.href = `/api/export.csv?${p}`;
      const hp = new URLSearchParams(p);
      hp.set("metric", els.metric.value);
      const [heatRes, devRes] = await Promise.all([
        fetch(`/api/heatmap?${hp}`), fetch("/api/devices"),
      ]);
      for (const res of [heatRes, devRes]) {
        if (!res.ok) {
          // The server explains setup problems (e.g. Google Sheet not shared) in "detail".
          const body = await res.json().catch(() => ({}));
          throw new Error(body.detail || `HTTP ${res.status}`);
        }
      }
      const heatJson = await heatRes.json();
      const devices = await devRes.json();
      renderCards(devices);
      renderHeat(heatJson.points);
      renderLegend();
      els.status.textContent = `${heatJson.count} mapped readings · updated ${new Date().toLocaleTimeString()}`;
    } catch (err) {
      els.status.textContent = `Problem: ${err.message}`;
    } finally {
      refreshing = false;
    }
  }

  for (const el of [els.metric, els.window, els.device, els.points]) el.addEventListener("change", refresh);
  els.device.addEventListener("change", () => { firstFit = true; });
  setInterval(() => { if (els.live.checked) refresh(); }, REFRESH_MS);
  refresh();
})();
