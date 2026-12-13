#include "io/async_writer.hpp"

#include <chrono>

#include "core/error.hpp"

namespace eh {

namespace {

/// Spins politely: yield first, then sleep briefly.
void backoff(unsigned& attempts) {
    if (attempts < 100) {
        ++attempts;
        std::this_thread::yield();
    } else {
        std::this_thread::sleep_for(std::chrono::microseconds(50));
    }
}

}  // namespace

AsyncSnapshotWriter::AsyncSnapshotWriter(std::unique_ptr<SnapshotSink> sink,
                                         std::size_t body_count, std::size_t queue_slots)
    : sink_(std::move(sink)),
      slots_(queue_slots == 0 ? 1 : queue_slots),
      free_(slots_.size()),
      full_(slots_.size()) {
    if (!sink_) throw ValidationError("async writer needs a sink");
    for (std::size_t i = 0; i < slots_.size(); ++i) {
        slots_[i].bodies.reserve(body_count);
        free_.try_push(i);
    }
    worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
}

AsyncSnapshotWriter::~AsyncSnapshotWriter() {
    try {
        close();
    } catch (...) {
        // Destructors must not throw; call close() explicitly to see errors.
    }
}

void AsyncSnapshotWriter::record_error() noexcept {
    if (!failed_.load(std::memory_order_relaxed)) {
        error_ = std::current_exception();
        failed_.store(true, std::memory_order_release);
    }
}

void AsyncSnapshotWriter::rethrow_if_failed() {
    if (failed_.load(std::memory_order_acquire)) std::rethrow_exception(error_);
}

void AsyncSnapshotWriter::write(std::uint64_t step, double time, const Bodies& bodies) {
    rethrow_if_failed();
    if (!worker_.joinable()) throw Error("async writer is already closed");

    std::size_t index = 0;
    unsigned attempts = 0;
    while (!free_.try_pop(index)) {
        rethrow_if_failed();
        backoff(attempts);
    }

    SnapshotFrame& slot = slots_[index];
    slot.step = step;
    slot.time = time;
    slot.bodies = bodies;  // reuses the reserved capacity
    full_.try_push(index);  // cannot fail: the queue holds every slot
}

void AsyncSnapshotWriter::run(std::stop_token stop) {
    unsigned attempts = 0;
    for (;;) {
        // Sample the stop request BEFORE popping: once it is set, every frame
        // the producer queued is already visible, so an empty queue means done.
        const bool stopping = stop.stop_requested();
        std::size_t index = 0;
        if (full_.try_pop(index)) {
            attempts = 0;
            if (!failed_.load(std::memory_order_relaxed)) {
                try {
                    sink_->write(slots_[index]);
                } catch (...) {
                    record_error();
                }
            }
            free_.try_push(index);
        } else if (stopping) {
            break;
        } else {
            backoff(attempts);
        }
    }

    if (!failed_.load(std::memory_order_relaxed)) {
        try {
            sink_->flush();
        } catch (...) {
            record_error();
        }
    }
}

void AsyncSnapshotWriter::close() {
    if (worker_.joinable()) {
        worker_.request_stop();
        worker_.join();
    }
    rethrow_if_failed();
}

}  // namespace eh
