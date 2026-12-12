// Plantower PMS5003 on a hardware UART (active mode, ~1 frame/s).
#pragma once

#include <Arduino.h>

#include "pms5003_frame.h"

class Pms5003Sensor {
 public:
  void begin(HardwareSerial& port, int rxPin, int txPin, uint32_t baud, size_t rxBufferBytes);

  // Drain the UART. Returns true if at least one valid frame arrived.
  // Call on every loop() pass.
  bool poll();

  const aq::PmsReading& latest() const { return parser_.reading(); }
  bool hasData() const { return lastFrameMs_ != 0; }
  uint32_t lastFrameMs() const { return lastFrameMs_; }
  const aq::Pms5003Parser& stats() const { return parser_; }

 private:
  HardwareSerial* port_ = nullptr;
  aq::Pms5003Parser parser_;
  uint32_t lastFrameMs_ = 0;
};
