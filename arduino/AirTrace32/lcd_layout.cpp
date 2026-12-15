#include "lcd_layout.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace aq {

namespace {

// "--" for a missing value, else a whole number.
void fmtValue(char* buf, size_t n, float v) {
  if (isnan(v)) {
    snprintf(buf, n, "--");
  } else {
    snprintf(buf, n, "%ld", static_cast<long>(lroundf(v)));
  }
}

void setLine(LcdLines out, uint8_t row, uint8_t cols, const char* text) {
  size_t len = strlen(text);
  for (size_t i = 0; i < cols; ++i) out[row][i] = i < len ? text[i] : ' ';
  out[row][cols] = '\0';
}

void gasLine(char* buf, size_t n, const DisplayState& s) {
  if (s.gasWarmupRemainingMs > 0) {
    snprintf(buf, n, "Gas warmup %lus",
             static_cast<unsigned long>((s.gasWarmupRemainingMs + 999) / 1000));
  } else {
    char v[12];
    fmtValue(v, sizeof v, s.gasPpm);
    snprintf(buf, n, "Gas %s ppm", v);
  }
}

void gpsLabel(char* buf, size_t n, const DisplayState& s) {
  if (s.gpsFix) {
    snprintf(buf, n, "%lusat", static_cast<unsigned long>(s.satellites));
  } else {
    snprintf(buf, n, "%s", s.gpsReceiving ? "srch" : "none");
  }
}

const char* wifi(const DisplayState& s) { return s.wifiLabel ? s.wifiLabel : "--"; }

}  // namespace

uint8_t lcdPageCount(uint8_t rows) { return rows >= 4 ? 1 : 2; }

void layoutLcd(const DisplayState& s, uint8_t cols, uint8_t rows, uint8_t page,
               LcdLines out) {
  if (cols > kLcdMaxCols) cols = kLcdMaxCols;
  if (rows > kLcdMaxRows) rows = kLcdMaxRows;
  if (rows == 0 || cols == 0) return;

  char pm25[12], pm10[12], gps[16], line[48];
  fmtValue(pm25, sizeof pm25, s.pm2_5);
  fmtValue(pm10, sizeof pm10, s.pm10);
  gpsLabel(gps, sizeof gps, s);

  // Rows not filled below stay blank.
  for (uint8_t r = 0; r < rows; ++r) setLine(out, r, cols, "");

  if (rows >= 4) {
    // 20x4: everything on one screen.
    snprintf(line, sizeof line, "PM2.5 %s  PM10 %s", pm25, pm10);
    setLine(out, 0, cols, line);
    gasLine(line, sizeof line, s);
    setLine(out, 1, cols, line);
    if (s.queued > 0) {
      snprintf(line, sizeof line, "BT %s Q%lu", s.bleConnected ? "laptop linked" : "waiting",
               static_cast<unsigned long>(s.queued));
    } else {
      snprintf(line, sizeof line, "BT %s", s.bleConnected ? "laptop linked" : "waiting");
    }
    setLine(out, 2, cols, line);
    snprintf(line, sizeof line, "GPS %s  WiFi %s", gps, wifi(s));
    setLine(out, 3, cols, line);
    return;
  }

  // 16x2 (or 20x2): two screens that take turns.
  char a[48], b[48];
  if (page % 2 == 0) {
    gasLine(a, sizeof a, s);
    snprintf(b, sizeof b, cols >= 18 ? "PM2.5 %s PM10 %s" : "P2.5 %s P10 %s", pm25, pm10);
  } else {
    snprintf(a, sizeof a, "GPS %s BT %s", gps, s.bleConnected ? "ok" : "--");
    if (s.queued > 0) {
      snprintf(b, sizeof b, "WiFi %s Q%lu", wifi(s), static_cast<unsigned long>(s.queued));
    } else {
      snprintf(b, sizeof b, "WiFi %s", wifi(s));
    }
  }
  setLine(out, 0, cols, a);
  if (rows >= 2) setLine(out, 1, cols, b);
}

}  // namespace aq
