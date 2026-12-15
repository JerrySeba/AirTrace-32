// Text layout for the I2C character LCD (16x2 or 20x4). Plain C++ so the
// host unit tests can check every line fits the screen.
//
// The screen shows the MQ-135 gas reading, GPS and Bluetooth status only.
// PM values and Wi-Fi are not shown (PM still goes out in the JSON packet).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace aq {

struct DisplayState {
  float gasPpm;                   // NAN until the MQ-135 has a reading
  uint32_t gasWarmupRemainingMs;  // > 0 while the MQ-135 heater warms up
  bool gpsFix;
  uint32_t satellites;
  bool gpsReceiving;              // NMEA arriving from the GPS module
  bool bleConnected;              // a laptop is connected over Bluetooth
};

const uint8_t kLcdMaxCols = 20;
const uint8_t kLcdMaxRows = 4;

typedef char LcdLines[kLcdMaxRows][kLcdMaxCols + 1];

// Writes `rows` lines into `out`, each exactly `cols` characters long (padded
// with spaces, cut if too long) so a line can overwrite the previous one
// without clearing the screen. cols and rows are clamped to 20 x 4.
//
//   16x2:  Gas 432 ppm          20x4:  Gas 432 ppm
//          GPS 7sat BT ok              GPS 7 satellites
//                                      BT laptop linked
void layoutLcd(const DisplayState& s, uint8_t cols, uint8_t rows, LcdLines out);

}  // namespace aq
