#pragma once

#include <cstddef>

namespace eh::view {

/// The time controls of the viewer as a headless state machine (spec 004 R10, A15).
///
/// Position is a fractional frame index. While playing it advances by
/// `dt * base_fps * speed` frames per `advance(dt)`. A replay has a known frame count and
/// can seek; a live source has `frame_count == 0` (unknown, never ends) and cannot.
class Playback {
public:
    static constexpr double kMinSpeed = 0.25;
    static constexpr double kMaxSpeed = 16.0;

    /// `frame_count` 0 means a live source. `base_fps` is the frame rate at speed 1.
    explicit Playback(std::size_t frame_count, double base_fps = 30.0);

    bool playing() const { return playing_; }
    bool ended() const { return ended_; }
    bool seekable() const { return count_ > 0; }
    double speed() const { return speed_; }
    std::size_t frame_count() const { return count_; }
    /// Frame to show now (the integer part of the position).
    std::size_t frame_index() const;

    void play();   ///< resumes; at the end it does nothing (use restart)
    void pause();
    void toggle();
    /// Pauses and moves one frame forward (stays on the last frame at the end).
    void step();
    /// Speed is clamped to [kMinSpeed, kMaxSpeed].
    void set_speed(double speed);
    void faster();  ///< doubles the speed
    void slower();  ///< halves the speed
    /// Moves to a frame (clamped to the last one) and keeps the play state; also clears
    /// `ended` unless it landed on the last frame while playing. Returns false for a live source.
    bool seek(std::size_t index);
    /// Back to frame 0 and playing.
    void restart();
    /// Advances the position by `dt` seconds of wall-clock time, if playing. Reaching the
    /// last frame of a replay stops there and sets `ended`.
    void advance(double dt);

private:
    std::size_t count_;
    double fps_;
    double position_ = 0.0;
    double speed_ = 1.0;
    bool playing_ = true;
    bool ended_ = false;
};

}  // namespace eh::view
