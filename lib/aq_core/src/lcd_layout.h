// Text layout for the I2C character LCD (16x2 or 20x4). Plain C++ so the
// host unit tests can check every line fits the screen.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace aq {

struct DisplayState {
  float pm2_5;                    // NAN when no PMS5003 data
  float pm10;                     // NAN when no PMS5003 data
  float gasPpm;                   // NAN until the MQ-135 has a reading
  uint32_t gasWarmupRemainingMs;  // > 0 while the MQ-135 heater warms up
  bool gpsFix;
  uint32_t satellites;
  bool gpsReceiving;
  const char* wifiLabel;  // "OK", "--", "OFF"
  bool bleConnected;      // a laptop is connected over Bluetooth
  size_t queued;          // packets waiting in the offline buffer
};

const uint8_t kLcdMaxCols = 20;
const uint8_t kLcdMaxRows = 4;

typedef char LcdLines[kLcdMaxRows][kLcdMaxCols + 1];

// Screens needed to show everything: 2 on a 2-row LCD (they take turns),
// 1 on a 4-row LCD.
uint8_t lcdPageCount(uint8_t rows);

// Writes `rows` lines into `out`, each exactly `cols` characters long (padded
// with spaces, cut if too long) so a line can overwrite the previous one
// without clearing the screen. cols and rows are clamped to 20 x 4.
void layoutLcd(const DisplayState& s, uint8_t cols, uint8_t rows, uint8_t page,
               LcdLines out);

}  // namespace aq
