#include "pms5003_frame.h"

#include <string.h>

namespace aq {

namespace {

inline uint16_t be16(const uint8_t* p) {
  return static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 8) | p[1]);
}

}  // namespace

Pms5003Parser::Pms5003Parser() { reset(); }

void Pms5003Parser::reset() {
  len_ = 0;
  memset(&reading_, 0, sizeof(reading_));
  framesOk_ = 0;
  checksumErrors_ = 0;
  lengthErrors_ = 0;
}

uint16_t Pms5003Parser::checksum(const uint8_t* frame) {
  uint16_t sum = 0;
  for (size_t i = 0; i < kFrameSize - 2; ++i) sum += frame[i];
  return sum;
}

bool Pms5003Parser::decode(const uint8_t* f, size_t len, PmsReading* out) {
  if (f == NULL || len < kFrameSize) return false;
  if (f[0] != kStart1 || f[1] != kStart2) return false;
  if (be16(f + 2) != kFrameLength) return false;
  if (checksum(f) != be16(f + 30)) return false;
  if (out != NULL) {
    out->pm1_0_cf1 = be16(f + 4);
    out->pm2_5_cf1 = be16(f + 6);
    out->pm10_cf1 = be16(f + 8);
    out->pm1_0_atm = be16(f + 10);
    out->pm2_5_atm = be16(f + 12);
    out->pm10_atm = be16(f + 14);
    out->count_0_3um = be16(f + 16);
    out->count_0_5um = be16(f + 18);
    out->count_1_0um = be16(f + 20);
    out->count_2_5um = be16(f + 22);
    out->count_5_0um = be16(f + 24);
    out->count_10um = be16(f + 26);
  }
  return true;
}

// Drop the first `from` bytes, then discard anything before the next possible
// start-of-frame so a 0x42 that appeared mid-frame can still be found.
void Pms5003Parser::resync(size_t from) {
  size_t i = from;
  while (i < len_) {
    if (buf_[i] == kStart1 && (i + 1 >= len_ || buf_[i + 1] == kStart2)) break;
    ++i;
  }
  size_t remaining = len_ - i;
  memmove(buf_, buf_ + i, remaining);
  len_ = remaining;
}

bool Pms5003Parser::feed(uint8_t byte) {
  buf_[len_++] = byte;

  // Header checks as early as possible so garbage is dropped quickly.
  if (len_ == 1 && buf_[0] != kStart1) {
    len_ = 0;
    return false;
  }
  if (len_ == 2 && buf_[1] != kStart2) {
    resync(1);
    return false;
  }
  if (len_ == 4 && be16(buf_ + 2) != kFrameLength) {
    ++lengthErrors_;
    resync(1);
    return false;
  }
  if (len_ < kFrameSize) return false;

  if (decode(buf_, len_, &reading_)) {
    ++framesOk_;
    len_ = 0;
    return true;
  }

  ++checksumErrors_;
  resync(1);
  // After resync the buffer may already hold a complete (shifted) frame
  // prefix; it will be validated as more bytes arrive. A full 32 bytes can't
  // be pending here because resync always drops at least one byte.
  return false;
}

}  // namespace aq
