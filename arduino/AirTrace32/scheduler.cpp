#include "scheduler.h"

namespace aq {

int Scheduler::add(TaskFn fn, uint32_t intervalMs, uint32_t nowMs, bool runImmediately) {
  if (count_ >= kMaxTasks || fn == NULL) return -1;
  Task& t = tasks_[count_];
  t.fn = fn;
  t.intervalMs = intervalMs;
  // Backdating lastRun by one interval makes the task due right away.
  t.lastRunMs = runImmediately ? nowMs - intervalMs : nowMs;
  t.enabled = true;
  return static_cast<int>(count_++);
}

void Scheduler::setEnabled(int id, bool enabled) {
  if (id >= 0 && static_cast<size_t>(id) < count_) tasks_[id].enabled = enabled;
}

void Scheduler::setInterval(int id, uint32_t intervalMs) {
  if (id >= 0 && static_cast<size_t>(id) < count_) tasks_[id].intervalMs = intervalMs;
}

size_t Scheduler::run(uint32_t nowMs) {
  size_t ran = 0;
  for (size_t i = 0; i < count_; ++i) {
    Task& t = tasks_[i];
    if (!t.enabled) continue;
    uint32_t elapsed = nowMs - t.lastRunMs;  // wrap-safe
    if (elapsed < t.intervalMs) continue;
    // Keep a steady cadence, but if we fell more than one interval behind
    // (e.g. a slow HTTP POST), skip the missed slots instead of bursting.
    if (elapsed >= 2 * t.intervalMs) {
      t.lastRunMs = nowMs;
    } else {
      t.lastRunMs += t.intervalMs;
    }
    t.fn(nowMs);
    ++ran;
  }
  return ran;
}

}  // namespace aq
