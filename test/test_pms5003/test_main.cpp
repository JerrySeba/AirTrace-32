#include <string.h>
#include <unity.h>

#include "pms5003_frame.h"

using aq::Pms5003Parser;
using aq::PmsReading;

namespace {

// Build a valid frame with the given atmospheric PM values.
void makeFrame(uint8_t* f, uint16_t pm1, uint16_t pm25, uint16_t pm10) {
  memset(f, 0, 32);
  f[0] = 0x42;
  f[1] = 0x4D;
  f[2] = 0x00;
  f[3] = 28;
  uint16_t words[13] = {static_cast<uint16_t>(pm1 + 1), static_cast<uint16_t>(pm25 + 2),
                        static_cast<uint16_t>(pm10 + 3), pm1, pm25, pm10,
                        1200, 400, 90, 12, 4, 1, 0x9700};
  for (int i = 0; i < 13; ++i) {
    f[4 + 2 * i] = static_cast<uint8_t>(words[i] >> 8);
    f[5 + 2 * i] = static_cast<uint8_t>(words[i] & 0xFF);
  }
  uint16_t sum = Pms5003Parser::checksum(f);
  f[30] = static_cast<uint8_t>(sum >> 8);
  f[31] = static_cast<uint8_t>(sum & 0xFF);
}

int feedAll(Pms5003Parser& p, const uint8_t* bytes, size_t n) {
  int frames = 0;
  for (size_t i = 0; i < n; ++i) {
    if (p.feed(bytes[i])) ++frames;
  }
  return frames;
}

}  // namespace

void setUp() {}
void tearDown() {}

void test_decodes_valid_frame() {
  uint8_t f[32];
  makeFrame(f, 78, 115, 164);
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, f, sizeof f));
  const PmsReading& r = p.reading();
  TEST_ASSERT_EQUAL_UINT16(78, r.pm1_0_atm);
  TEST_ASSERT_EQUAL_UINT16(115, r.pm2_5_atm);
  TEST_ASSERT_EQUAL_UINT16(164, r.pm10_atm);
  TEST_ASSERT_EQUAL_UINT16(79, r.pm1_0_cf1);
  TEST_ASSERT_EQUAL_UINT16(117, r.pm2_5_cf1);
  TEST_ASSERT_EQUAL_UINT16(167, r.pm10_cf1);
  TEST_ASSERT_EQUAL_UINT16(1200, r.count_0_3um);
  TEST_ASSERT_EQUAL_UINT16(1, r.count_10um);
  TEST_ASSERT_EQUAL_UINT32(1, p.framesOk());
}

// A hand-assembled frame with its checksum written out, to guard against an
// endianness or offset mistake shared by makeFrame() and the parser.
void test_decodes_known_byte_sequence() {
  const uint8_t f[32] = {0x42, 0x4D, 0x00, 0x1C, 0x00, 0x05, 0x00, 0x08, 0x00, 0x09, 0x00,
                         0x05, 0x00, 0x08, 0x00, 0x09, 0x03, 0x7B, 0x01, 0x09, 0x00, 0x2E,
                         0x00, 0x06, 0x00, 0x00, 0x00, 0x00, 0x97, 0x00, 0x02, 0x2A};
  TEST_ASSERT_EQUAL_HEX16(0x022A, Pms5003Parser::checksum(f));
  PmsReading r;
  TEST_ASSERT_TRUE(Pms5003Parser::decode(f, 32, &r));
  TEST_ASSERT_EQUAL_UINT16(5, r.pm1_0_atm);
  TEST_ASSERT_EQUAL_UINT16(8, r.pm2_5_atm);
  TEST_ASSERT_EQUAL_UINT16(9, r.pm10_atm);
  TEST_ASSERT_EQUAL_UINT16(891, r.count_0_3um);
  TEST_ASSERT_EQUAL_UINT16(265, r.count_0_5um);
  TEST_ASSERT_EQUAL_UINT16(46, r.count_1_0um);
}

void test_rejects_bad_checksum() {
  uint8_t f[32];
  makeFrame(f, 10, 20, 30);
  f[13] ^= 0x01;  // corrupt PM2.5 atm
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(0, feedAll(p, f, sizeof f));
  TEST_ASSERT_EQUAL_UINT32(1, p.checksumErrors());
  TEST_ASSERT_FALSE(Pms5003Parser::decode(f, 32, NULL));
}

void test_rejects_bad_length_field() {
  uint8_t f[32];
  makeFrame(f, 10, 20, 30);
  f[3] = 20;
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(0, feedAll(p, f, sizeof f));
  TEST_ASSERT_EQUAL_UINT32(1, p.lengthErrors());
}

void test_skips_leading_garbage() {
  uint8_t stream[40];
  const uint8_t junk[8] = {0x00, 0xFF, 0x42, 0x00, 0x4D, 0x13, 0x42, 0x42};
  memcpy(stream, junk, 8);
  makeFrame(stream + 8, 1, 2, 3);
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, stream, sizeof stream));
  TEST_ASSERT_EQUAL_UINT16(2, p.reading().pm2_5_atm);
}

void test_back_to_back_frames() {
  uint8_t stream[96];
  makeFrame(stream, 1, 2, 3);
  makeFrame(stream + 32, 4, 5, 6);
  makeFrame(stream + 64, 7, 8, 9);
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(3, feedAll(p, stream, sizeof stream));
  TEST_ASSERT_EQUAL_UINT16(8, p.reading().pm2_5_atm);
}

// A truncated frame (bytes lost in a UART overflow) followed by a good one:
// the parser must find the good frame's header inside the bytes it buffered.
void test_resyncs_after_truncated_frame() {
  uint8_t good[32];
  makeFrame(good, 11, 22, 33);
  uint8_t stream[32 + 20];
  memcpy(stream, good, 20);  // first 20 bytes of a frame, rest lost
  makeFrame(stream + 20, 11, 22, 33);
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, stream, sizeof stream));
  TEST_ASSERT_EQUAL_UINT16(22, p.reading().pm2_5_atm);
  TEST_ASSERT_EQUAL_UINT32(1, p.checksumErrors());
}

// A 0x42 0x4D pair can appear inside the payload (e.g. a count of 0x424D).
// After the false start fails, the real frame must still be recovered.
void test_false_header_inside_payload() {
  uint8_t stream[3 + 32];
  stream[0] = 0x42;
  stream[1] = 0x4D;
  stream[2] = 0x00;  // looks like the start of a length field, then mismatches
  makeFrame(stream + 3, 9, 99, 199);
  Pms5003Parser p;
  TEST_ASSERT_EQUAL_INT(1, feedAll(p, stream, sizeof stream));
  TEST_ASSERT_EQUAL_UINT16(99, p.reading().pm2_5_atm);
}

void test_noise_never_yields_frames() {
  Pms5003Parser p;
  uint32_t x = 12345;
  int frames = 0;
  for (int i = 0; i < 20000; ++i) {
    x = x * 1103515245u + 12345u;
    if (p.feed(static_cast<uint8_t>(x >> 16))) ++frames;
  }
  // Random bytes would need header + length + checksum to match by chance.
  TEST_ASSERT_EQUAL_INT(0, frames);
}

void test_decode_rejects_short_buffer() {
  uint8_t f[32];
  makeFrame(f, 1, 2, 3);
  TEST_ASSERT_FALSE(Pms5003Parser::decode(f, 31, NULL));
  TEST_ASSERT_FALSE(Pms5003Parser::decode(NULL, 32, NULL));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_decodes_valid_frame);
  RUN_TEST(test_decodes_known_byte_sequence);
  RUN_TEST(test_rejects_bad_checksum);
  RUN_TEST(test_rejects_bad_length_field);
  RUN_TEST(test_skips_leading_garbage);
  RUN_TEST(test_back_to_back_frames);
  RUN_TEST(test_resyncs_after_truncated_frame);
  RUN_TEST(test_false_header_inside_payload);
  RUN_TEST(test_noise_never_yields_frames);
  RUN_TEST(test_decode_rejects_short_buffer);
  return UNITY_END();
}
