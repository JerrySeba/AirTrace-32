#include "lcd_display.h"

#include <Wire.h>
#include <string.h>

#include "config.h"

LcdDisplay::~LcdDisplay() { delete lcd_; }

bool LcdDisplay::begin(const uint8_t* addrs, size_t count, uint8_t cols, uint8_t rows) {
  // Wire.begin() is done in main with the pins and clock from config.h.
  for (size_t i = 0; i < count; ++i) {
    Wire.beginTransmission(addrs[i]);
    if (Wire.endTransmission() == 0) {
      addr_ = addrs[i];
      break;
    }
  }
  if (addr_ == 0) return false;

  cols_ = cols > aq::kLcdMaxCols ? aq::kLcdMaxCols : cols;
  rows_ = rows > aq::kLcdMaxRows ? aq::kLcdMaxRows : rows;
  lcd_ = new LiquidCrystal_I2C(addr_, cols_, rows_);
  lcd_->init();
  lcd_->backlight();
  lcd_->clear();
  lcd_->setCursor(0, 0);
  lcd_->print(F("AirTrace 32"));
  if (rows_ > 1) {
    lcd_->setCursor(0, 1);
    lcd_->print(F("Starting..."));
  }
  memset(shown_, 0, sizeof shown_);
  return true;
}

void LcdDisplay::render(const DisplayState& s) {
  if (lcd_ == nullptr) return;

  // On a 2-row screen the readings and the status take turns.
  uint32_t perPage = LCD_PAGE_MS / DISPLAY_INTERVAL_MS;
  if (perPage == 0) perPage = 1;
  uint8_t page = static_cast<uint8_t>((frames_++ / perPage) % aq::lcdPageCount(rows_));

  aq::LcdLines lines;
  aq::layoutLcd(s, cols_, rows_, page, lines);
  // Rewrite only rows that changed: no clear(), so no flicker, and less I2C
  // traffic (each character is several slow PCF8574 writes).
  for (uint8_t r = 0; r < rows_; ++r) {
    if (strcmp(lines[r], shown_[r]) == 0) continue;
    lcd_->setCursor(0, r);
    lcd_->print(lines[r]);
    memcpy(shown_[r], lines[r], sizeof shown_[r]);
  }
}
