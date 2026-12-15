#include "pms5003_sensor.h"

void Pms5003Sensor::begin(HardwareSerial& port, int rxPin, int txPin, uint32_t baud,
                          size_t rxBufferBytes) {
  port_ = &port;
  port_->setRxBufferSize(rxBufferBytes);  // must precede begin()
  port_->begin(baud, SERIAL_8N1, rxPin, txPin);
}

bool Pms5003Sensor::poll() {
  if (port_ == nullptr) return false;
  bool gotFrame = false;
  while (port_->available() > 0) {
    if (parser_.feed(static_cast<uint8_t>(port_->read()))) {
      gotFrame = true;
      lastFrameMs_ = millis();
      if (lastFrameMs_ == 0) lastFrameMs_ = 1;  // 0 means "never"
    }
  }
  return gotFrame;
}
