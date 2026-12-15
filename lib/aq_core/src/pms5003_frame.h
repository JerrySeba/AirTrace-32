// PMS5003 32-byte frame parser.
//
// Pure C++ (no Arduino dependency) so it can be unit tested on the host with
// `pio test -e native`.
//
// Frame layout (Plantower PMS5003 datasheet, active mode):
//   [0]  0x42  start char 1
//   [1]  0x4D  start char 2
//   [2..3]     frame length, big endian (always 28 = 2*13 data words + 2 checksum)
//   [4..5]     PM1.0  CF=1 (ug/m3)
//   [6..7]     PM2.5  CF=1
//   [8..9]     PM10   CF=1
//   [10..11]   PM1.0  atmospheric environment
//   [12..13]   PM2.5  atmospheric environment
//   [14..15]   PM10   atmospheric environment
//   [16..27]   particle counts per 0.1 L for >0.3, >0.5, >1.0, >2.5, >5.0, >10 um
//   [28..29]   reserved
//   [30..31]   checksum = sum of bytes [0..29], big endian
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace aq {

struct PmsReading {
  uint16_t pm1_0_cf1;
  uint16_t pm2_5_cf1;
  uint16_t pm10_cf1;
  uint16_t pm1_0_atm;  // atmospheric values are what the dossier asks for
  uint16_t pm2_5_atm;
  uint16_t pm10_atm;
  uint16_t count_0_3um;
  uint16_t count_0_5um;
  uint16_t count_1_0um;
  uint16_t count_2_5um;
  uint16_t count_5_0um;
  uint16_t count_10um;
};

class Pms5003Parser {
 public:
  static const size_t kFrameSize = 32;
  static const uint8_t kStart1 = 0x42;
  static const uint8_t kStart2 = 0x4D;
  static const uint16_t kFrameLength = 28;

  Pms5003Parser();

  // Feed one byte from the UART. Returns true when this byte completes a
  // frame that passed header, length and checksum validation; the decoded
  // values are then available from reading(). Bad frames are dropped and the
  // parser resynchronises on the next 0x42 0x4D inside the bytes it has.
  bool feed(uint8_t byte);

  const PmsReading& reading() const { return reading_; }

  uint32_t framesOk() const { return framesOk_; }
  uint32_t checksumErrors() const { return checksumErrors_; }
  uint32_t lengthErrors() const { return lengthErrors_; }

  void reset();

  // Decode an already-captured 32-byte frame. Returns false if invalid.
  static bool decode(const uint8_t* frame, size_t len, PmsReading* out);

  static uint16_t checksum(const uint8_t* frame);

 private:
  void resync(size_t from);

  uint8_t buf_[kFrameSize];
  size_t len_;
  PmsReading reading_;
  uint32_t framesOk_;
  uint32_t checksumErrors_;
  uint32_t lengthErrors_;
};

}  // namespace aq
