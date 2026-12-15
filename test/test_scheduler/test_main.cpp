#include <unity.h>

#include "scheduler.h"

namespace {
int callsA;
int callsB;
uint32_t lastNow;
void taskA(uint32_t now) {
  ++callsA;
  lastNow = now;
}
void taskB(uint32_t) { ++callsB; }
}  // namespace

void setUp() {
  callsA = 0;
  callsB = 0;
  lastNow = 0;
}
void tearDown() {}

void test_runs_immediately_then_on_interval() {
  aq::Scheduler s;
  s.add(taskA, 1000, 0);
  s.run(0);
  TEST_ASSERT_EQUAL_INT(1, callsA);
  s.run(999);
  TEST_ASSERT_EQUAL_INT(1, callsA);
  s.run(1000);
  TEST_ASSERT_EQUAL_INT(2, callsA);
  s.run(2000);
  TEST_ASSERT_EQUAL_INT(3, callsA);
  TEST_ASSERT_EQUAL_UINT32(2000, lastNow);
}

void test_delayed_start() {
  aq::Scheduler s;
  s.add(taskA, 500, 100, false);
  s.run(100);
  s.run(599);
  TEST_ASSERT_EQUAL_INT(0, callsA);
  s.run(600);
  TEST_ASSERT_EQUAL_INT(1, callsA);
}

void test_independent_intervals() {
  aq::Scheduler s;
  s.add(taskA, 100, 0);
  s.add(taskB, 250, 0);
  for (uint32_t t = 0; t <= 1000; t += 10) s.run(t);
  TEST_ASSERT_EQUAL_INT(11, callsA);  // 0,100,...,1000
  TEST_ASSERT_EQUAL_INT(5, callsB);   // 0,250,500,750,1000
}

void test_no_drift_with_jittery_loop() {
  aq::Scheduler s;
  s.add(taskA, 100, 0);
  // Loop runs at uneven times; calls should still average one per 100 ms.
  uint32_t t = 0;
  for (int i = 0; i < 1000; ++i) {
    t += 7 + (i % 5);  // 7..11 ms steps
    s.run(t);
  }
  int expected = static_cast<int>(t / 100) + 1;
  TEST_ASSERT_INT_WITHIN(1, expected, callsA);
}

void test_skips_missed_slots_after_stall() {
  aq::Scheduler s;
  s.add(taskA, 100, 0);
  s.run(0);
  s.run(1050);  // stalled for 10 intervals
  TEST_ASSERT_EQUAL_INT(2, callsA);
  s.run(1060);
  TEST_ASSERT_EQUAL_INT(2, callsA);  // no burst of catch-up calls
  s.run(1150);
  TEST_ASSERT_EQUAL_INT(3, callsA);
}

void test_millis_wraparound() {
  aq::Scheduler s;
  uint32_t start = 0xFFFFFF00u;
  s.add(taskA, 0x200, start, false);
  s.run(0xFFFFFFFFu);
  TEST_ASSERT_EQUAL_INT(0, callsA);
  s.run(0x00000100u);  // 0x200 after start, wrapped
  TEST_ASSERT_EQUAL_INT(1, callsA);
}

void test_disable_and_interval_change() {
  aq::Scheduler s;
  int id = s.add(taskA, 100, 0);
  s.run(0);
  s.setEnabled(id, false);
  s.run(500);
  TEST_ASSERT_EQUAL_INT(1, callsA);
  s.setEnabled(id, true);
  s.setInterval(id, 1000);
  s.run(600);
  TEST_ASSERT_EQUAL_INT(1, callsA);
  s.run(1000);
  TEST_ASSERT_EQUAL_INT(2, callsA);
}

void test_table_full() {
  aq::Scheduler s;
  for (size_t i = 0; i < aq::Scheduler::kMaxTasks; ++i) TEST_ASSERT_TRUE(s.add(taskA, 10, 0) >= 0);
  TEST_ASSERT_EQUAL_INT(-1, s.add(taskA, 10, 0));
  TEST_ASSERT_EQUAL_INT(-1, aq::Scheduler().add(NULL, 10, 0));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_runs_immediately_then_on_interval);
  RUN_TEST(test_delayed_start);
  RUN_TEST(test_independent_intervals);
  RUN_TEST(test_no_drift_with_jittery_loop);
  RUN_TEST(test_skips_missed_slots_after_stall);
  RUN_TEST(test_millis_wraparound);
  RUN_TEST(test_disable_and_interval_change);
  RUN_TEST(test_table_full);
  return UNITY_END();
}
