#include "lcd_layout.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

namespace aq {

namespace {

void setLine(LcdLines out, uint8_t row, uint8_t cols, const char* text) {
  size_t len = strlen(text);
  for (size_t i = 0; i < cols; ++i) out[row][i] = i < len ? text[i] : ' ';
  out[row][cols] = '\0';
}

void gasLine(char* buf, size_t n, const DisplayState& s) {
  if (s.gasWarmupRemainingMs > 0) {
    snprintf(buf, n, "Gas warmup %lus",
             static_cast<unsigned long>((s.gasWarmupRemainingMs + 999) / 1000));
  } else if (isnan(s.gasPpm)) {
    snprintf(buf, n, "Gas -- ppm");
  } else {
    snprintf(buf, n, "Gas %ld ppm", static_cast<long>(lroundf(s.gasPpm)));
  }
}

}  // namespace

void layoutLcd(const DisplayState& s, uint8_t cols, uint8_t rows, LcdLines out) {
  if (cols > kLcdMaxCols) cols = kLcdMaxCols;
  if (rows > kLcdMaxRows) rows = kLcdMaxRows;
  if (rows == 0 || cols == 0) return;

  char line[48];
  for (uint8_t r = 0; r < rows; ++r) setLine(out, r, cols, "");

  gasLine(line, sizeof line, s);
  setLine(out, 0, cols, line);
  if (rows < 2) return;

  unsigned long sats = static_cast<unsigned long>(s.satellites);
  if (rows >= 3) {
    // 20x4: GPS and Bluetooth each get their own row, in words.
    if (s.gpsFix) {
      snprintf(line, sizeof line, "GPS %lu satellites", sats);
    } else {
      snprintf(line, sizeof line, "GPS %s", s.gpsReceiving ? "searching" : "no data");
    }
    setLine(out, 1, cols, line);
    snprintf(line, sizeof line, "BT %s", s.bleConnected ? "laptop linked" : "waiting");
    setLine(out, 2, cols, line);
    return;
  }

  // 16x2: GPS and Bluetooth share the second row.
  char gps[16];
  if (s.gpsFix) {
    snprintf(gps, sizeof gps, "%lusat", sats);
  } else {
    snprintf(gps, sizeof gps, "%s", s.gpsReceiving ? "srch" : "none");
  }
  snprintf(line, sizeof line, "GPS %s BT %s", gps, s.bleConnected ? "ok" : "--");
  setLine(out, 1, cols, line);
}

}  // namespace aq
