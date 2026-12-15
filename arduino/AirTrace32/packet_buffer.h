// RAM ring buffer of serialised telemetry packets for offline resilience.
//
// When Wi-Fi drops during a field walk, packets queue here and are flushed
// oldest-first on reconnection. When full, the oldest packet is overwritten
// (newest data wins) and dropped() is incremented.
#pragma once

#include <stddef.h>
#include <stdint.h>
#include <string.h>

namespace aq {

template <size_t Capacity, size_t SlotSize>
class PacketBuffer {
 public:
  PacketBuffer() : head_(0), count_(0), dropped_(0) {}

  // Copies a NUL-terminated packet. Returns false (and stores nothing) if the
  // packet does not fit in a slot.
  bool push(const char* packet) {
    size_t len = strlen(packet);
    if (len + 1 > SlotSize) return false;
    if (count_ == Capacity) {
      // Overwrite oldest.
      head_ = (head_ + 1) % Capacity;
      --count_;
      ++dropped_;
    }
    size_t tail = (head_ + count_) % Capacity;
    memcpy(slots_[tail], packet, len + 1);
    ++count_;
    return true;
  }

  // Oldest packet, or NULL when empty. Valid until the next push/pop.
  const char* peek() const { return count_ == 0 ? NULL : slots_[head_]; }

  bool pop() {
    if (count_ == 0) return false;
    head_ = (head_ + 1) % Capacity;
    --count_;
    return true;
  }

  size_t size() const { return count_; }
  bool empty() const { return count_ == 0; }
  bool full() const { return count_ == Capacity; }
  uint32_t dropped() const { return dropped_; }
  static size_t capacity() { return Capacity; }
  static size_t slotSize() { return SlotSize; }

 private:
  char slots_[Capacity][SlotSize];
  size_t head_;
  size_t count_;
  uint32_t dropped_;
};

}  // namespace aq
