#include "view/live_source.hpp"

#include "core/error.hpp"

namespace eh::view {

LiveSource::LiveSource(Scenario scenario, RunOptions options)
    : scenario_(std::move(scenario)), options_(std::move(options)), initial_(scenario_.bodies) {
    options_.on_state = [this](std::uint64_t step, double time, const Bodies& bodies,
                               const Diagnostics& diagnostics, double energy_drift) {
        return observe(step, time, bodies, diagnostics, energy_drift);
    };
}

LiveSource::~LiveSource() { stop(); }

void LiveSource::start() {
    if (state() != State::Idle) return;
    state_.store(State::Running, std::memory_order_release);
    thread_ = std::thread([this] {
        try {
            result_ = run_simulation(std::move(scenario_), options_);
            state_.store(State::Finished, std::memory_order_release);
        } catch (const std::exception& e) {
            error_ = e.what();
            state_.store(State::Failed, std::memory_order_release);
        }
    });
}

void LiveSource::stop() {
    {
        const std::lock_guard lock(mutex_);
        stop_.store(true, std::memory_order_relaxed);
    }
    resume_.notify_all();
    if (thread_.joinable()) thread_.join();
}

bool LiveSource::observe(std::uint64_t step, double time, const Bodies& bodies,
                         const Diagnostics& diagnostics, double energy_drift) {
    Slot& slot = frames_.back();
    slot.frame.step = step;
    slot.frame.time = time;
    slot.frame.bodies = bodies;
    slot.diagnostics = {initial_.size() - bodies.size(), energy_drift, diagnostics};
    frames_.publish();

    if (paused_.load(std::memory_order_relaxed)) {  // the only place that can block
        std::unique_lock lock(mutex_);
        resume_.wait(lock, [this] {
            return stop_.load(std::memory_order_relaxed) ||
                   !paused_.load(std::memory_order_relaxed) || steps_allowed_ > 0;
        });
        if (steps_allowed_ > 0) --steps_allowed_;
    }
    return !stop_.load(std::memory_order_relaxed);
}

bool LiveSource::next(SnapshotFrame& frame) {
    if (!frames_.acquire()) return false;
    frame = frames_.front().frame;
    diagnostics_ = frames_.front().diagnostics;
    ++delivered_;
    return true;
}

void LiveSource::seek(std::size_t) { throw ValidationError("a live run cannot seek"); }

void LiveSource::set_paused(bool paused) {
    {
        const std::lock_guard lock(mutex_);
        paused_.store(paused, std::memory_order_relaxed);
        steps_allowed_ = 0;
    }
    resume_.notify_all();
}

void LiveSource::step_once() {
    {
        const std::lock_guard lock(mutex_);
        if (!paused_.load(std::memory_order_relaxed)) return;
        ++steps_allowed_;
    }
    resume_.notify_all();
}

std::string LiveSource::error() const { return state() == State::Failed ? error_ : std::string(); }

}  // namespace eh::view
