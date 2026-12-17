#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <exception>
#include <mutex>
#include <string>
#include <thread>

#include "io/scenario.hpp"
#include "sim/simulation.hpp"
#include "view/frame_source.hpp"
#include "view/triple_buffer.hpp"

namespace eh::view {

/// What the simulation thread reports with a frame, for the HUD (spec 004 R11).
struct LiveDiagnostics {
    std::uint64_t merges = 0;
    double energy_drift = 0.0;
    Diagnostics diagnostics;
};

/// A frame source that runs a simulation on its own thread and delivers its newest
/// state (spec 004 R2, R3).
///
/// The simulation never waits for the consumer, except when it was paused on purpose
/// with set_paused(). All member functions are for one consumer thread.
class LiveSource {
public:
    enum class State { Idle, Running, Finished, Failed };

    /// Does not start anything yet: a caller can first make sure it is able to display.
    /// `options.on_state` is replaced.
    LiveSource(Scenario scenario, RunOptions options);
    /// Stops the run and waits for its files to be closed.
    ~LiveSource();
    LiveSource(const LiveSource&) = delete;
    LiveSource& operator=(const LiveSource&) = delete;

    void start();
    /// Asks the run to stop after the step in progress and joins the thread.
    void stop();

    // FrameSource. next() copies the newest frame if there is one not yet delivered.
    bool next(SnapshotFrame& frame);
    bool seekable() const { return false; }
    std::size_t frame_count() const { return 0; }
    std::size_t position() const { return delivered_; }
    [[noreturn]] void seek(std::size_t index);

    /// Diagnostics that came with the frame of the last successful next().
    const LiveDiagnostics& diagnostics() const { return diagnostics_; }
    /// The state the run starts from.
    const Bodies& initial_bodies() const { return initial_; }

    /// Holds the simulation thread between two steps, or releases it.
    void set_paused(bool paused);
    bool paused() const { return paused_.load(std::memory_order_relaxed); }
    /// While paused, lets exactly one more step run.
    void step_once();

    State state() const { return state_.load(std::memory_order_acquire); }
    /// Why the run failed; empty unless state() is Failed.
    std::string error() const;
    /// The outcome of the run; valid once state() is Finished.
    const RunResult& result() const { return result_; }

private:
    struct Slot {
        SnapshotFrame frame;
        LiveDiagnostics diagnostics;
    };

    bool observe(std::uint64_t step, double time, const Bodies& bodies,
                 const Diagnostics& diagnostics, double energy_drift);

    Scenario scenario_;
    RunOptions options_;
    Bodies initial_;
    TripleBuffer<Slot> frames_;
    LiveDiagnostics diagnostics_;  // consumer side
    std::size_t delivered_ = 0;    // consumer side

    std::atomic<State> state_{State::Idle};
    std::atomic<bool> stop_{false};
    std::atomic<bool> paused_{false};
    std::mutex mutex_;  // guards steps_allowed_ and the waits on resume_
    std::condition_variable resume_;
    std::size_t steps_allowed_ = 0;

    RunResult result_;    // written by the thread, read after Finished
    std::string error_;   // written by the thread, read after Failed
    std::thread thread_;
};

static_assert(FrameSource<LiveSource>);

}  // namespace eh::view
