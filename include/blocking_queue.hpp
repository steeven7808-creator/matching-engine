#pragma once

#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <optional>
#include <queue>
#include <stdexcept>
#include <utility>

namespace me {

// Bounded FIFO queue for any number of producers and consumers.
// A full queue blocks producers (backpressure) instead of growing forever.
template <typename T>
class BlockingQueue {
 public:
  explicit BlockingQueue(std::size_t capacity) : capacity_(capacity) {
    if (capacity == 0) throw std::invalid_argument("capacity must be > 0");
  }

  BlockingQueue(const BlockingQueue&) = delete;
  BlockingQueue& operator=(const BlockingQueue&) = delete;

  // Blocks while full. Returns false if the queue was closed.
  bool push(T value) {
    {
      std::unique_lock<std::mutex> lock(mutex_);
      not_full_.wait(lock,
                     [this] { return closed_ || items_.size() < capacity_; });
      if (closed_) return false;
      items_.push(std::move(value));
    }  // unlock first, so the woken thread can take the mutex right away
    not_empty_.notify_one();
    return true;
  }

  // Blocks while empty. Returns nullopt once closed and fully drained.
  std::optional<T> pop() {
    std::optional<T> value;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      not_empty_.wait(lock, [this] { return closed_ || !items_.empty(); });
      if (items_.empty()) return std::nullopt;
      value.emplace(std::move(items_.front()));
      items_.pop();
    }
    not_full_.notify_one();
    return value;
  }

  // Rejects new items and wakes every waiter. Queued items can still be popped.
  void close() {
    {
      const std::lock_guard<std::mutex> lock(mutex_);
      closed_ = true;
    }
    not_empty_.notify_all();
    not_full_.notify_all();
  }

 private:
  const std::size_t capacity_;
  std::mutex mutex_;  // guards items_ and closed_
  std::condition_variable not_empty_;
  std::condition_variable not_full_;
  std::queue<T> items_;
  bool closed_ = false;
};

}  // namespace me
