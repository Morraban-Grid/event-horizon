#pragma once

#include <array>
#include <atomic>
#include <cstdint>

namespace eh::view {

/// Lock-free "latest value wins" hand-off between one producer thread and one consumer
/// thread (spec 004 R2).
///
/// There are three slots: the producer owns one, the consumer owns another and the third
/// is in the middle. Publishing and acquiring each swap the caller's slot with the middle
/// one in a single atomic exchange, so neither side ever waits for the other. A value
/// that is replaced before the consumer looks is dropped.
template <class T>
class TripleBuffer {
public:
    /// Producer: the slot to fill. Its contents are unspecified (an older value).
    T& back() { return slots_[back_]; }

    /// Producer: makes back() the newest value and takes another slot to fill.
    void publish() {
        back_ = middle_.exchange(static_cast<std::uint8_t>(back_ | kFresh),
                                 std::memory_order_acq_rel) & kIndex;
    }

    /// Consumer: if a value was published since the last call, makes it front() and
    /// returns true.
    bool acquire() {
        if (!(middle_.load(std::memory_order_relaxed) & kFresh)) return false;
        front_ = middle_.exchange(front_, std::memory_order_acq_rel) & kIndex;
        return true;
    }

    /// Consumer: the value taken by the last successful acquire().
    const T& front() const { return slots_[front_]; }

private:
    static constexpr std::uint8_t kIndex = 3;
    static constexpr std::uint8_t kFresh = 4;

    std::array<T, 3> slots_{};
    std::atomic<std::uint8_t> middle_{1};
    std::uint8_t back_ = 0;   // touched only by the producer
    std::uint8_t front_ = 2;  // touched only by the consumer
};

}  // namespace eh::view
