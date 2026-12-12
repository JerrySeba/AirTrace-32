// Template for include/secrets.h (which is git-ignored).
//
//   cp include/secrets.example.h include/secrets.h
//
// then edit secrets.h. With these empty defaults the node runs in serial-only
// mode: it prints every JSON packet to the serial monitor and never uses Wi-Fi.
#pragma once

#define WIFI_SSID ""
#define WIFI_PASSWORD ""

// HTTP endpoint that accepts the telemetry JSON as a POST body, for example the
// Phase 2 ingest API: "http://192.168.1.50:8000/api/telemetry".
// Leave empty to disable uploads.
#define INGEST_URL ""

// Optional value sent in an "X-API-Key" header. Leave empty to omit it.
#define INGEST_API_KEY ""
