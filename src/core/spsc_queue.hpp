#pragma once

#include <atomic>
#include <cstddef>
#include <vector>

namespace eh {

/// Bounded lock-free queue for exactly one producer thread and one consumer
/// thread. Neither operation blocks; callers decide how to wait.
///
/// The producer may only call try_push, the consumer only try_pop.
template <class T>
class SpscQueue {
public:
    /// Creates a queue that holds up to `capacity` elements.
    explicit SpscQueue(std::size_t capacity) : buffer_(capacity + 1) {}

    SpscQueue(const SpscQueue&) = delete;
    SpscQueue& operator=(const SpscQueue&) = delete;

    std::size_t capacity() const { return buffer_.size() - 1; }

    /// Producer side. Returns false when the queue is full.
    bool try_push(const T& value) {
        const std::size_t tail = tail_.load(std::memory_order_relaxed);
        const std::size_t next = advance(tail);
        if (next == head_.load(std::memory_order_acquire)) return false;
        buffer_[tail] = value;
        tail_.store(next, std::memory_order_release);
        return true;
    }

    /// Consumer side. Returns false when the queue is empty.
    bool try_pop(T& out) {
        const std::size_t head = head_.load(std::memory_order_relaxed);
        if (head == tail_.load(std::memory_order_acquire)) return false;
        out = buffer_[head];
        head_.store(advance(head), std::memory_order_release);
        return true;
    }

private:
    std::size_t advance(std::size_t i) const { return i + 1 == buffer_.size() ? 0 : i + 1; }

    // Producer and consumer indices live on separate cache lines.
    alignas(64) std::atomic<std::size_t> head_{0};
    alignas(64) std::atomic<std::size_t> tail_{0};
    std::vector<T> buffer_;
};

}  // namespace eh
