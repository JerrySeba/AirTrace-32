#include <math.h>
#include <stdio.h>
#include <unity.h>

#include "moving_average.h"
#include "packet_buffer.h"

void setUp() {}
void tearDown() {}

void test_average_empty_is_nan() {
  aq::MovingAverage<10> avg;
  TEST_ASSERT_TRUE(isnan(avg.average()));
  TEST_ASSERT_EQUAL_UINT(0, avg.count());
}

void test_average_partial_window() {
  aq::MovingAverage<10> avg;
  avg.add(10);
  avg.add(20);
  avg.add(30);
  TEST_ASSERT_EQUAL_FLOAT(20.0f, avg.average());
  TEST_ASSERT_EQUAL_UINT(3, avg.count());
  TEST_ASSERT_FALSE(avg.full());
}

void test_average_slides_over_last_10() {
  aq::MovingAverage<10> avg;
  for (int i = 1; i <= 15; ++i) avg.add(static_cast<float>(i));
  // Window holds 6..15 -> mean 10.5
  TEST_ASSERT_TRUE(avg.full());
  TEST_ASSERT_EQUAL_FLOAT(10.5f, avg.average());
}

void test_average_suppresses_single_spike() {
  aq::MovingAverage<10> avg;
  for (int i = 0; i < 9; ++i) avg.add(40);
  avg.add(400);  // exhaust plume
  TEST_ASSERT_EQUAL_FLOAT(76.0f, avg.average());
}

void test_average_ignores_nan() {
  aq::MovingAverage<10> avg;
  avg.add(5);
  avg.add(NAN);
  avg.add(15);
  TEST_ASSERT_EQUAL_UINT(2, avg.count());
  TEST_ASSERT_EQUAL_FLOAT(10.0f, avg.average());
}

void test_average_clear() {
  aq::MovingAverage<10> avg;
  avg.add(1);
  avg.clear();
  TEST_ASSERT_TRUE(isnan(avg.average()));
}

void test_buffer_fifo_order() {
  aq::PacketBuffer<4, 16> buf;
  TEST_ASSERT_NULL(buf.peek());
  TEST_ASSERT_TRUE(buf.push("a"));
  TEST_ASSERT_TRUE(buf.push("b"));
  TEST_ASSERT_EQUAL_STRING("a", buf.peek());
  TEST_ASSERT_TRUE(buf.pop());
  TEST_ASSERT_EQUAL_STRING("b", buf.peek());
  TEST_ASSERT_TRUE(buf.pop());
  TEST_ASSERT_TRUE(buf.empty());
  TEST_ASSERT_FALSE(buf.pop());
}

void test_buffer_overwrites_oldest_when_full() {
  aq::PacketBuffer<3, 16> buf;
  char s[4];
  for (int i = 0; i < 5; ++i) {
    snprintf(s, sizeof s, "p%d", i);
    buf.push(s);
  }
  TEST_ASSERT_TRUE(buf.full());
  TEST_ASSERT_EQUAL_UINT32(2, buf.dropped());
  TEST_ASSERT_EQUAL_STRING("p2", buf.peek());
  buf.pop();
  TEST_ASSERT_EQUAL_STRING("p3", buf.peek());
  buf.pop();
  TEST_ASSERT_EQUAL_STRING("p4", buf.peek());
}

void test_buffer_rejects_oversized_packet() {
  aq::PacketBuffer<2, 4> buf;
  TEST_ASSERT_TRUE(buf.push("abc"));  // 3 chars + NUL fits exactly
  TEST_ASSERT_FALSE(buf.push("abcd"));
  TEST_ASSERT_EQUAL_UINT(1, buf.size());
}

void test_buffer_wraps_many_times() {
  aq::PacketBuffer<3, 8> buf;
  char s[8];
  for (int i = 0; i < 100; ++i) {
    snprintf(s, sizeof s, "%d", i);
    buf.push(s);
    TEST_ASSERT_EQUAL_STRING(s, buf.peek());
    buf.pop();
  }
  TEST_ASSERT_TRUE(buf.empty());
  TEST_ASSERT_EQUAL_UINT32(0, buf.dropped());
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_average_empty_is_nan);
  RUN_TEST(test_average_partial_window);
  RUN_TEST(test_average_slides_over_last_10);
  RUN_TEST(test_average_suppresses_single_spike);
  RUN_TEST(test_average_ignores_nan);
  RUN_TEST(test_average_clear);
  RUN_TEST(test_buffer_fifo_order);
  RUN_TEST(test_buffer_overwrites_oldest_when_full);
  RUN_TEST(test_buffer_rejects_oversized_packet);
  RUN_TEST(test_buffer_wraps_many_times);
  return UNITY_END();
}
