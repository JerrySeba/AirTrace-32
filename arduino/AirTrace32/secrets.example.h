// Template for include/secrets.h (which is git-ignored).
//
//   cp include/secrets.example.h include/secrets.h
//
// then edit secrets.h. With these empty defaults the node runs in serial-only
// mode: it prints every JSON packet to the serial monitor and sends it over
// Bluetooth to the dashboard page on your laptop, and never uses Wi-Fi.
// Fill these in only if the node should also upload by itself over Wi-Fi.
#pragma once

#define WIFI_SSID ""
#define WIFI_PASSWORD ""

// Dashboard endpoint that accepts the telemetry JSON as a POST body:
//   "https://YOUR-APP.vercel.app/api/readings"   (deployed on Vercel)
//   "http://192.168.1.50:8000/api/readings"      (laptop on the same Wi-Fi)
// Leave empty to disable Wi-Fi uploads.
#define INGEST_URL ""

// Must equal AIRTRACE_API_KEY on the server if you set one there. Leave empty to omit it.
#define INGEST_API_KEY ""
