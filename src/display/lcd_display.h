// I2C character LCD (HD44780 + PCF8574 backpack, 16x2 or 20x4) status screen:
// MQ-135 gas reading, GPS and Bluetooth (layout in lib/aq_core/lcd_layout.h).
//
// Wiring: VCC to VIN (5 V), not 3V3. On 3.3 V the backlight lights but the
// characters have too little voltage to show. If the backlight is on and the
// screen is blank (or shows a row of solid boxes), turn the blue contrast
// potentiometer on the back with a small screwdriver.
#pragma once

#include <Arduino.h>
#include <LiquidCrystal_I2C.h>

#include "lcd_layout.h"

using DisplayState = aq::DisplayState;

class LcdDisplay {
 public:
  ~LcdDisplay();

  // Probes each I2C address in turn (0x27 for a PCF8574T backpack, 0x3F for a
  // PCF8574AT) and uses the first that answers. Returns false if none does;
  // the node keeps running without a screen.
  bool begin(const uint8_t* addrs, size_t count, uint8_t cols, uint8_t rows);
  void render(const DisplayState& s);
  bool present() const { return lcd_ != nullptr; }
  uint8_t address() const { return addr_; }

 private:
  LiquidCrystal_I2C* lcd_ = nullptr;
  uint8_t addr_ = 0;
  uint8_t cols_ = 16;
  uint8_t rows_ = 2;
  aq::LcdLines shown_ = {};  // what is on the glass now, to skip unchanged rows
};
