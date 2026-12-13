#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <thread>
#include <vector>

#include "core/spsc_queue.hpp"
#include "io/snapshot.hpp"

namespace eh {

/// Moves snapshot output to a dedicated thread so disk I/O never stalls the
/// physics loop.
///
/// A fixed pool of frame buffers circulates between the simulation thread
/// and the writer thread through two lock-free SPSC queues, so after the
/// initial reservation no memory is allocated per snapshot. When every
/// buffer is in flight, write() waits (back-pressure); frames are never
/// dropped and always reach the sink in order.
///
/// Thread contract: write() and close() must be called from one single
/// thread (the producer).
///
/// Errors: if the sink throws, the writer thread stores the exception and
/// keeps draining so the producer cannot deadlock. The next write() or
/// close() rethrows it on the producer thread.
class AsyncSnapshotWriter {
public:
    /// `body_count` sizes the pooled buffers; `queue_slots` is the number of
    /// frames that can be in flight (at least 1).
    AsyncSnapshotWriter(std::unique_ptr<SnapshotSink> sink, std::size_t body_count,
                        std::size_t queue_slots = 8);

    /// Closes the writer, discarding any error (use close() to observe it).
    ~AsyncSnapshotWriter();

    AsyncSnapshotWriter(const AsyncSnapshotWriter&) = delete;
    AsyncSnapshotWriter& operator=(const AsyncSnapshotWriter&) = delete;

    /// Copies the state into a pooled buffer and queues it for writing.
    void write(std::uint64_t step, double time, const Bodies& bodies);

    /// Writes all pending frames, flushes the sink and stops the thread.
    /// Idempotent. Rethrows the first sink error, if any.
    void close();

private:
    void run(std::stop_token stop);
    void record_error() noexcept;
    void rethrow_if_failed();

    std::unique_ptr<SnapshotSink> sink_;
    std::vector<SnapshotFrame> slots_;
    SpscQueue<std::size_t> free_;  // slot indices ready to be filled (consumer -> producer)
    SpscQueue<std::size_t> full_;  // slot indices ready to be written (producer -> consumer)
    std::exception_ptr error_;
    std::atomic<bool> failed_{false};
    std::jthread worker_;
};

}  // namespace eh
