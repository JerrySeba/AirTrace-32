// Telemetry JSON payload builder (schema: dossier section 5).
//
// Written with snprintf instead of a JSON library so it runs unchanged in the
// host unit tests and never allocates on the heap.
//
// Missing values are encoded as JSON null: pass NaN for a float, a NULL
// timestamp, or gpsFix = false (lat/lng become null).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace aq {

struct Telemetry {
  const char* deviceId;
  const char* timestampUtc;  // "YYYY-MM-DDTHH:MM:SSZ" or NULL if clock unknown
  double lat;
  double lng;
  bool gpsFix;
  float pm1_0;
  float pm2_5;
  float pm10;
  float mq135Ppm;
  float tempC;
  float humidityPct;
  bool mq135WarmedUp;
  uint16_t sampleWindow;
  uint32_t uptimeMs;  // extra field, lets the backend order packets with no clock
};

// Writes the payload into `out`. Returns the length written (excluding NUL),
// or -1 if `out` was too small (out is then an empty string).
int buildTelemetryJson(const Telemetry& t, char* out, size_t outSize);

// Formats Unix seconds as ISO-8601 UTC ("2026-12-12T07:15:00Z").
// Returns false for negative times or if `outSize` < 21.
bool formatIso8601Utc(int64_t epochSeconds, char* out, size_t outSize);

// Unix seconds from a UTC calendar date/time (e.g. a GPS fix). Returns -1 if
// any field is out of range.
int64_t epochFromUtc(int year, int month, int day, int hour, int minute, int second);

}  // namespace aq
