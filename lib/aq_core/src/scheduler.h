// Cooperative millis()-based scheduler: no delay(), so the PMS5003 and NEO-6M
// UARTs can be drained on every loop() pass.
//
// The caller passes the current time in, which keeps this testable on the host
// and makes it correct across the 49-day millis() wrap (unsigned subtraction).
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace aq {

typedef void (*TaskFn)(uint32_t nowMs);

class Scheduler {
 public:
  static const size_t kMaxTasks = 12;

  Scheduler() : count_(0) {}

  // Runs `fn` every `intervalMs`. If `runImmediately`, the first call happens
  // on the first run(); otherwise one interval after `nowMs`.
  // Returns the task id, or -1 if the table is full.
  int add(TaskFn fn, uint32_t intervalMs, uint32_t nowMs, bool runImmediately = true);

  void setEnabled(int id, bool enabled);
  void setInterval(int id, uint32_t intervalMs);

  // Call from loop(). Runs every due task once. Returns how many ran.
  size_t run(uint32_t nowMs);

  size_t size() const { return count_; }

 private:
  struct Task {
    TaskFn fn;
    uint32_t intervalMs;
    uint32_t lastRunMs;
    bool enabled;
  };
  Task tasks_[kMaxTasks];
  size_t count_;
};

}  // namespace aq
