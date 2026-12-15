// AirTrace 32: read the node live over Bluetooth (Web Bluetooth) or a USB
// cable (Web Serial) and save every packet to the dashboard API, which writes
// it to the Google Sheet.
//
// Both need Chrome or Edge on a desktop, and a secure page (https:// or
// http://localhost). The node sends the same JSON packet over both links; over
// Bluetooth it arrives in pieces ended by "\n" (see src/net/ble_link.h).
(() => {
  "use strict";

  // Must match AQ_BLE_SERVICE_UUID / AQ_BLE_TELEMETRY_UUID in src/net/ble_link.h.
  const BLE_SERVICE_UUID = "4fc40001-42e0-47d1-baa9-d6aa65a07eb1";
  const BLE_TELEMETRY_UUID = "4fc40002-42e0-47d1-baa9-d6aa65a07eb1";
  const RETRY_MS = 15000;
  const MAX_QUEUE = 2000;          // ~5.5 h of packets at one per 10 s
  const QUEUE_KEY = "airtrace.unsent";
  const KEY_KEY = "airtrace.apiKey";

  const $ = (id) => document.getElementById(id);
  const els = {
    bt: $("live-bt"), usb: $("live-usb"), stop: $("live-stop"), state: $("live-state"),
    vals: $("live-values"), save: $("live-save"), useLaptop: $("live-laptop-loc"),
    apiKey: $("live-api-key"), help: $("live-help"),
  };
  if (!els.bt) return;

  let link = null;          // { kind: "bluetooth"|"usb", close(): Promise }
  let wantConnected = false;
  let laptopPos = null;     // { lat, lng, accuracy }
  let geoWatch = null;
  let stats = { received: 0, saved: 0 };
  let queue = loadQueue();

  els.apiKey.value = localStorage.getItem(KEY_KEY) || "";
  els.apiKey.addEventListener("change", () => {
    localStorage.setItem(KEY_KEY, els.apiKey.value.trim());
    flush();
  });

  // -------------------------------------------------------------- support
  const hasBt = "bluetooth" in navigator;
  const hasUsb = "serial" in navigator;
  els.bt.disabled = !hasBt;
  els.usb.disabled = !hasUsb;
  if (!window.isSecureContext) {
    showHelp("Bluetooth and USB only work on an https:// page or on http://localhost.");
  } else if (!hasBt) {
    showHelp("This browser has no Web Bluetooth. Use Google Chrome or Microsoft Edge on the laptop. " +
      "On Linux, open chrome://flags/#enable-experimental-web-platform-features, set it to Enabled " +
      "and restart Chrome (the Snap version of Chromium can't use Bluetooth; use Google Chrome). " +
      (hasUsb ? "The USB cable option works meanwhile." : ""));
  }

  function showHelp(text) {
    els.help.textContent = text;
    els.help.hidden = !text;
  }

  function setState(text, kind = "") {
    els.state.textContent = text;
    els.state.dataset.kind = kind;
    els.stop.hidden = !wantConnected;
    els.bt.hidden = els.usb.hidden = wantConnected;
  }

  // -------------------------------------------------------------- packets
  let partial = "";
  function feedText(text, via) {
    partial += text;
    let nl;
    while ((nl = partial.indexOf("\n")) >= 0) {
      const line = partial.slice(0, nl).trim();
      partial = partial.slice(nl + 1);
      if (line.startsWith("{")) handleLine(line, via);
    }
    if (partial.length > 4096) partial = "";  // garbage without newlines
  }

  function handleLine(line, via) {
    let pkt;
    try { pkt = JSON.parse(line); } catch { return; }  // boot text, half a line
    if (!pkt || !pkt.device_id || !pkt.sensors) return;
    stats.received++;
    // The node has no clock until GPS time or NTP; stamp it with the laptop's.
    if (!pkt.timestamp_utc) pkt.timestamp_utc = new Date().toISOString().replace(/\.\d+Z$/, "Z");
    pkt.location = pkt.location || { lat: null, lng: null, gps_fix: false };
    if (pkt.location.gps_fix && pkt.location.lat != null) {
      pkt.location.source = "gps";
    } else if (els.useLaptop.checked && laptopPos) {
      pkt.location = { lat: +laptopPos.lat.toFixed(6), lng: +laptopPos.lng.toFixed(6),
                       gps_fix: false, source: "laptop" };
    }
    pkt.via = via;
    if (pkt.status) delete pkt.status.uptime_ms;  // not stored
    renderValues(pkt);
    if (els.save.checked) {
      queue.push(pkt);
      if (queue.length > MAX_QUEUE) queue.splice(0, queue.length - MAX_QUEUE);
      saveQueue();
      flush();
    }
  }

  const f = (v, d = 0) => (v == null ? "–" : Number(v).toFixed(d));
  let lastPkt = null;
  function renderValues(p) {
    if (!p) return;
    lastPkt = p;
    const s = p.sensors, l = p.location;
    const where = l.lat == null ? "no position"
      : `${l.lat.toFixed(5)}, ${l.lng.toFixed(5)} (${l.source === "laptop" ? "laptop" : "GPS"})`;
    const warm = p.status && p.status.mq135_warmed_up === false ? " (warming up)" : "";
    els.vals.innerHTML = `
      <div>PM2.5<b>${f(s.pm2_5_ugm3)}</b></div>
      <div>PM10<b>${f(s.pm10_ugm3)}</b></div>
      <div>PM1.0<b>${f(s.pm1_0_ugm3)}</b></div>
      <div>MQ-135<b>${f(s.mq135_ppm)} ppm${warm}</b></div>
      <div class="wide">Position<b>${where}</b></div>
      <div class="wide">Packets<b>${stats.received} received · ${stats.saved} saved${queue.length ? ` · ${queue.length} waiting` : ""}</b></div>`;
    els.vals.hidden = false;
  }

  // -------------------------------------------------------------- saving
  function loadQueue() {
    try { return JSON.parse(localStorage.getItem(QUEUE_KEY)) || []; } catch { return []; }
  }
  function saveQueue() {
    try { localStorage.setItem(QUEUE_KEY, JSON.stringify(queue)); } catch { /* storage full */ }
  }

  let flushing = false;
  let lastError = "";
  async function flush() {
    if (flushing || !queue.length) return;
    flushing = true;
    try {
      const batch = queue.slice(0, 200);
      const headers = { "Content-Type": "application/json" };
      const key = els.apiKey.value.trim();
      if (key) headers["X-API-Key"] = key;
      const res = await fetch("/api/readings", { method: "POST", headers, body: JSON.stringify(batch) });
      if (res.ok) {
        queue.splice(0, batch.length);
        saveQueue();
        stats.saved += batch.length;
        lastError = "";
        renderValues(lastPkt);
        if (queue.length) setTimeout(flush, 0);
      } else {
        const body = await res.json().catch(() => ({}));
        let detail = body.detail;
        if (Array.isArray(detail)) detail = detail.map((d) => d.msg).join("; ");
        lastError = res.status === 401
          ? "the server wants an API key: enter it under Settings below"
          : `${detail || "HTTP " + res.status}`;
        if (res.status === 422) {  // a packet the server will never accept: drop it
          queue.splice(0, batch.length);
          saveQueue();
        }
      }
    } catch (err) {
      lastError = `offline (${err.message}), will retry`;
    } finally {
      flushing = false;
      if (lastError) setState(`${linkLabel()} · not saved: ${lastError}`, "warn");
      else if (link) setState(`${linkLabel()} · saving to Google Sheet`, "ok");
    }
  }
  setInterval(flush, RETRY_MS);
  if (queue.length) flush();

  function linkLabel() {
    if (!link) return wantConnected ? "Reconnecting" : "Not connected";
    return link.kind === "bluetooth" ? `Bluetooth: ${link.name}` : "USB cable";
  }

  // -------------------------------------------------------------- laptop GPS
  function startLaptopLocation() {
    if (!els.useLaptop.checked || geoWatch != null || !("geolocation" in navigator)) return;
    geoWatch = navigator.geolocation.watchPosition(
      (p) => { laptopPos = { lat: p.coords.latitude, lng: p.coords.longitude, accuracy: p.coords.accuracy }; },
      () => { laptopPos = null; },
      { enableHighAccuracy: true, maximumAge: 30000 });
  }
  els.useLaptop.addEventListener("change", () => {
    if (els.useLaptop.checked) startLaptopLocation();
    else if (geoWatch != null) { navigator.geolocation.clearWatch(geoWatch); geoWatch = null; laptopPos = null; }
  });

  // -------------------------------------------------------------- Bluetooth
  async function connectBluetooth() {
    let device;
    try {
      device = await navigator.bluetooth.requestDevice({
        filters: [{ services: [BLE_SERVICE_UUID] }, { namePrefix: "AirTrace" }],
        optionalServices: [BLE_SERVICE_UUID],
      });
    } catch (err) {
      if (err.name !== "NotFoundError") setState(`Bluetooth: ${err.message}`, "warn");
      return;  // user closed the chooser
    }
    wantConnected = true;
    startLaptopLocation();
    device.addEventListener("gattserverdisconnected", () => {
      if (!wantConnected) return;
      link = null;
      setState(`Bluetooth link to ${device.name} lost, reconnecting…`, "warn");
      reconnect(device, 1000);
    });
    await openGatt(device);
  }

  async function openGatt(device) {
    setState(`Connecting to ${device.name || "node"}…`);
    const server = await device.gatt.connect();
    const svc = await server.getPrimaryService(BLE_SERVICE_UUID);
    const ch = await svc.getCharacteristic(BLE_TELEMETRY_UUID);
    partial = "";
    ch.addEventListener("characteristicvaluechanged", (e) =>
      feedText(new TextDecoder().decode(e.target.value), "bluetooth"));
    await ch.startNotifications();
    link = { kind: "bluetooth", name: device.name || "node",
             close: async () => { if (device.gatt.connected) device.gatt.disconnect(); } };
    setState(`${linkLabel()} · waiting for the next packet (every 10 s)`, "ok");
    // Show the latest packet straight away instead of waiting up to 10 s.
    try {
      const v = await ch.readValue();
      const text = new TextDecoder().decode(v);
      const p = text.startsWith("{") ? JSON.parse(text) : null;
      if (p && p.sensors) renderValues(normalise(p));
    } catch { /* not important */ }
  }

  // Preview only (not saved; the next notification is the one that's saved).
  function normalise(p) {
    p.location = p.location || { lat: null, lng: null };
    return p;
  }

  async function reconnect(device, delay) {
    await new Promise((r) => setTimeout(r, delay));
    if (!wantConnected) return;
    try {
      await openGatt(device);
    } catch {
      setState(`Can't reach ${device.name}. Is it powered and in range? Retrying…`, "warn");
      reconnect(device, Math.min(delay * 2, 30000));
    }
  }

  // -------------------------------------------------------------- USB serial
  async function connectUsb() {
    let port;
    try {
      port = await navigator.serial.requestPort();
    } catch {
      return;  // chooser closed
    }
    try {
      await port.open({ baudRate: 115200 });
      // Don't hold the ESP32 in reset through the auto-reset transistors.
      await port.setSignals({ dataTerminalReady: false, requestToSend: false }).catch(() => {});
    } catch (err) {
      setState(`USB: ${err.message}. Close the Arduino Serial Monitor first.`, "warn");
      return;
    }
    wantConnected = true;
    startLaptopLocation();
    let reader;
    link = { kind: "usb", close: async () => { try { await reader.cancel(); } catch { /* */ } } };
    setState(`${linkLabel()} · waiting for the next packet (every 10 s)`, "ok");
    partial = "";
    const decoder = new TextDecoder();
    try {
      while (port.readable && wantConnected) {
        reader = port.readable.getReader();
        try {
          for (;;) {
            const { value, done } = await reader.read();
            if (done) break;
            feedText(decoder.decode(value, { stream: true }), "usb");
          }
        } finally {
          reader.releaseLock();
        }
      }
    } catch (err) {
      setState(`USB cable unplugged (${err.message})`, "warn");
    }
    await port.close().catch(() => {});
    link = null;
    wantConnected = false;
    setState("Not connected");
  }

  async function disconnect() {
    wantConnected = false;
    const l = link;
    link = null;
    if (l) await l.close();
    setState("Not connected");
  }

  els.bt.addEventListener("click", () => connectBluetooth().catch((e) => {
    setState(`Bluetooth: ${e.message}`, "warn");
    wantConnected = false;
  }));
  els.usb.addEventListener("click", () => connectUsb());
  els.stop.addEventListener("click", () => disconnect());
  setState("Not connected");
})();
