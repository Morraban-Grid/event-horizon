#include "view/playback.hpp"

#include <algorithm>
#include <cmath>

#include "core/error.hpp"

namespace eh::view {

Playback::Playback(std::size_t frame_count, double base_fps) : count_(frame_count), fps_(base_fps) {
    if (!std::isfinite(base_fps) || base_fps <= 0.0) throw ValidationError("base_fps must be positive");
}

std::size_t Playback::frame_index() const { return static_cast<std::size_t>(position_); }

void Playback::play() {
    if (!ended_) playing_ = true;
}

void Playback::pause() { playing_ = false; }

void Playback::toggle() {
    if (playing_) pause();
    else play();
}

void Playback::step() {
    playing_ = false;
    const double next = std::floor(position_) + 1.0;
    if (count_ > 0 && next > static_cast<double>(count_ - 1)) {
        position_ = static_cast<double>(count_ - 1);
        return;
    }
    position_ = next;
}

void Playback::set_speed(double speed) {
    if (!std::isfinite(speed)) return;
    speed_ = std::clamp(speed, kMinSpeed, kMaxSpeed);
}

void Playback::faster() { set_speed(speed_ * 2.0); }
void Playback::slower() { set_speed(speed_ * 0.5); }

bool Playback::seek(std::size_t index) {
    if (count_ == 0) return false;
    const std::size_t last = count_ - 1;
    position_ = static_cast<double>(std::min(index, last));
    ended_ = false;
    if (playing_ && index >= last) {  // landed on the end while playing: it is over
        ended_ = true;
        playing_ = false;
    }
    return true;
}

void Playback::restart() {
    position_ = 0.0;
    ended_ = false;
    playing_ = true;
}

void Playback::advance(double dt) {
    if (!playing_ || !(dt > 0.0)) return;
    position_ += dt * fps_ * speed_;
    if (count_ > 0 && position_ >= static_cast<double>(count_ - 1)) {
        position_ = static_cast<double>(count_ - 1);
        ended_ = true;
        playing_ = false;
    }
}

}  // namespace eh::view
