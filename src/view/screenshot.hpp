#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>

#include "view/camera.hpp"
#include "view/image.hpp"

namespace eh::view {

/// Everything `event-horizon-view screenshot` needs (spec 004 R16).
struct ScreenshotOptions {
    std::filesystem::path input;           ///< a binary snapshot file
    std::optional<std::size_t> frame;      ///< frame index; default 0 ...
    std::optional<double> time;            ///< ... or the frame nearest to this time
    int width = 1280;
    int height = 720;
    double yaw = 0.6;                      ///< radians
    double pitch = 0.4;
    double zoom = 1.0;                     ///< > 1 moves closer than the auto-framing
    double fov_y = 1.0;
    bool orthographic = false;
    TargetMode target = TargetMode::CenterOfMass;
    std::uint32_t target_id = 0;
    std::size_t trails = 0;                ///< trail length in frames (0 = no trails)
    bool lensing = true;
    double min_pixels = 2.0;
    int threads = 0;
};

/// Renders one frame of a snapshot file with the software renderer. Errors name the
/// option at fault (`--frame`, `--time`, `--size`, `--zoom`, ...): ValidationError for
/// bad values, IoError for a missing or malformed file.
Image render_screenshot(const ScreenshotOptions& options);

/// Parses "WIDTHxHEIGHT" (both in [16, 16384]). Throws ValidationError naming `--size`.
void parse_size(const std::string& text, int& width, int& height);

}  // namespace eh::view
