#pragma once

#include <filesystem>

namespace eh::view::gl {

struct ReplayOptions {
    std::filesystem::path input;
    int width = 1280;
    int height = 720;
    /// For automated checks: exit after this many displayed frames (0 = run until closed)
    /// and, if `capture` is set, save the last displayed frame, HUD included, as a PNG.
    int max_frames = 0;
    std::filesystem::path capture;
};

/// Opens a window and plays a snapshot file until the user quits (spec 004 R1, R10 to R14).
/// Throws eh::Error; if no window or OpenGL 3.3 context can be created the message points
/// to the `screenshot` command (R18).
void run_replay(const ReplayOptions& options);

}  // namespace eh::view::gl
