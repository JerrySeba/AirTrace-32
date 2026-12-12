#include "telemetry.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>

namespace aq {

namespace {

// Small append-only writer that tracks overflow.
struct Writer {
  char* buf;
  size_t size;
  size_t pos;
  bool overflow;

  void raw(const char* s) { fmt("%s", s); }

  __attribute__((format(printf, 2, 3))) void fmt(const char* f, ...) {
    if (overflow) return;
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(buf + pos, size - pos, f, ap);
    va_end(ap);
    if (n < 0 || static_cast<size_t>(n) >= size - pos) {
      overflow = true;
      return;
    }
    pos += static_cast<size_t>(n);
  }

  void number(float v, int decimals) {
    if (!isfinite(v)) {
      raw("null");
    } else {
      fmt("%.*f", decimals, static_cast<double>(v));
    }
  }

  // Strings here come from config/clock code, but escape anyway so a bad
  // device id can never produce invalid JSON.
  void string(const char* s) {
    if (s == NULL) {
      raw("null");
      return;
    }
    raw("\"");
    for (const char* p = s; *p; ++p) {
      unsigned char c = static_cast<unsigned char>(*p);
      if (c == '"' || c == '\\') {
        fmt("\\%c", c);
      } else if (c < 0x20) {
        fmt("\\u%04x", c);
      } else {
        fmt("%c", c);
      }
    }
    raw("\"");
  }

  void boolean(bool b) { raw(b ? "true" : "false"); }
};

}  // namespace

int buildTelemetryJson(const Telemetry& t, char* out, size_t outSize) {
  if (out == NULL || outSize == 0) return -1;
  Writer w = {out, outSize, 0, false};
  out[0] = '\0';

  w.raw("{\"device_id\":");
  w.string(t.deviceId);
  w.raw(",\"timestamp_utc\":");
  w.string(t.timestampUtc);

  w.raw(",\"location\":{\"lat\":");
  if (t.gpsFix && isfinite(t.lat)) {
    w.fmt("%.6f", t.lat);
  } else {
    w.raw("null");
  }
  w.raw(",\"lng\":");
  if (t.gpsFix && isfinite(t.lng)) {
    w.fmt("%.6f", t.lng);
  } else {
    w.raw("null");
  }
  w.raw(",\"gps_fix\":");
  w.boolean(t.gpsFix);

  w.raw("},\"sensors\":{\"pm1_0_ugm3\":");
  w.number(t.pm1_0, 1);
  w.raw(",\"pm2_5_ugm3\":");
  w.number(t.pm2_5, 1);
  w.raw(",\"pm10_ugm3\":");
  w.number(t.pm10, 1);
  w.raw(",\"mq135_ppm\":");
  w.number(t.mq135Ppm, 1);
  w.raw(",\"temp_c\":");
  w.number(t.tempC, 1);
  w.raw(",\"humidity_pct\":");
  w.number(t.humidityPct, 1);

  w.raw("},\"status\":{\"mq135_warmed_up\":");
  w.boolean(t.mq135WarmedUp);
  w.fmt(",\"sample_window\":%u", static_cast<unsigned>(t.sampleWindow));
  w.fmt(",\"uptime_ms\":%lu", static_cast<unsigned long>(t.uptimeMs));
  w.raw("}}");

  if (w.overflow) {
    out[0] = '\0';
    return -1;
  }
  return static_cast<int>(w.pos);
}

bool formatIso8601Utc(int64_t epochSeconds, char* out, size_t outSize) {
  if (epochSeconds < 0 || out == NULL || outSize < 21) return false;
  int64_t days = epochSeconds / 86400;
  int64_t secs = epochSeconds % 86400;

  // Howard Hinnant's civil_from_days (proleptic Gregorian).
  int64_t z = days + 719468;
  int64_t era = z / 146097;
  int64_t doe = z - era * 146097;
  int64_t yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  int64_t y = yoe + era * 400;
  int64_t doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  int64_t mp = (5 * doy + 2) / 153;
  int64_t d = doy - (153 * mp + 2) / 5 + 1;
  int64_t m = mp < 10 ? mp + 3 : mp - 9;
  if (m <= 2) ++y;

  int n = snprintf(out, outSize, "%04d-%02d-%02dT%02d:%02d:%02dZ", static_cast<int>(y),
                   static_cast<int>(m), static_cast<int>(d), static_cast<int>(secs / 3600),
                   static_cast<int>((secs % 3600) / 60), static_cast<int>(secs % 60));
  return n == 20;
}

int64_t epochFromUtc(int year, int month, int day, int hour, int minute, int second) {
  if (year < 1970 || month < 1 || month > 12 || day < 1 || day > 31 || hour < 0 || hour > 23 ||
      minute < 0 || minute > 59 || second < 0 || second > 60) {
    return -1;
  }
  // Howard Hinnant's days_from_civil.
  int64_t y = month <= 2 ? year - 1 : year;
  int64_t era = y / 400;
  int64_t yoe = y - era * 400;
  int64_t mp = month > 2 ? month - 3 : month + 9;
  int64_t doy = (153 * mp + 2) / 5 + day - 1;
  int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  int64_t days = era * 146097 + doe - 719468;
  return days * 86400 + hour * 3600 + minute * 60 + second;
}

}  // namespace aq
