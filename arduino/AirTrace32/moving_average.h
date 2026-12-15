// Fixed-window moving average (edge DSP filter from dossier section 5).
#pragma once

#include <math.h>
#include <stddef.h>

namespace aq {

template <size_t N>
class MovingAverage {
 public:
  MovingAverage() { clear(); }

  // Non-finite samples (NaN from a failed read) are ignored.
  void add(float sample) {
    if (!isfinite(sample)) return;
    samples_[head_] = sample;
    head_ = (head_ + 1) % N;
    if (count_ < N) ++count_;
  }

  // Mean of the samples held (fewer than N while the window fills).
  // NaN when empty, so callers can serialise it as JSON null.
  float average() const {
    if (count_ == 0) return NAN;
    // Summing at most N values each time avoids running-sum float drift.
    double sum = 0;
    for (size_t i = 0; i < count_; ++i) sum += samples_[i];
    return static_cast<float>(sum / count_);
  }

  size_t count() const { return count_; }
  bool full() const { return count_ == N; }
  static size_t window() { return N; }

  void clear() {
    head_ = 0;
    count_ = 0;
  }

 private:
  float samples_[N];
  size_t head_;
  size_t count_;
};

}  // namespace aq
