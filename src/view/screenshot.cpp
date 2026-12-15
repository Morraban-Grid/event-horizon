#include "view/screenshot.hpp"

#include <cmath>
#include <string>

#include "core/error.hpp"
#include "view/frame_source.hpp"
#include "view/scene.hpp"
#include "view/soft_renderer.hpp"
#include "view/trails.hpp"

namespace eh::view {

void parse_size(const std::string& text, int& width, int& height) {
    const auto bad = [&] {
        return ValidationError("--size '" + text + "': expected WIDTHxHEIGHT with both in [16, 16384], e.g. 1280x720");
    };
    const std::size_t x = text.find('x');
    if (x == std::string::npos || x == 0 || x + 1 >= text.size()) throw bad();
    long w = 0, h = 0;
    try {
        std::size_t used = 0;
        w = std::stol(text.substr(0, x), &used);
        if (used != x) throw bad();
        h = std::stol(text.substr(x + 1), &used);
        if (used != text.size() - x - 1) throw bad();
    } catch (const std::logic_error&) {
        throw bad();
    }
    if (w < 16 || w > 16384 || h < 16 || h > 16384) throw bad();
    width = static_cast<int>(w);
    height = static_cast<int>(h);
}

Image render_screenshot(const ScreenshotOptions& o) {
    if (o.width < 16 || o.height < 16) throw ValidationError("--size: the image must be at least 16x16");
    if (!(o.zoom > 0.0) || !std::isfinite(o.zoom)) throw ValidationError("--zoom must be positive");
    if (!(o.fov_y > 0.0 && o.fov_y < 3.0)) throw ValidationError("--fov must be in (0, 3) radians");
    if (o.frame && o.time) throw ValidationError("--frame and --time cannot be used together");

    ReplaySource source(o.input);
    std::size_t frame_index = o.frame.value_or(0);
    if (o.time) {
        // The frame whose time is nearest to the requested one (ties: the earlier frame).
        SnapshotFrame f;
        double best = 0.0;
        bool first = true;
        std::size_t k = 0;
        frame_index = 0;
        while (source.next(f)) {
            const double d = std::fabs(f.time - *o.time);
            if (first || d < best) {
                best = d;
                frame_index = k;
                first = false;
            }
            ++k;
        }
    }
    if (frame_index >= source.frame_count()) {
        throw ValidationError("--frame " + std::to_string(frame_index) + " is out of range (the file has " +
                              std::to_string(source.frame_count()) + " frames, 0 to " +
                              std::to_string(source.frame_count() - 1) + ")");
    }

    // Trails: feed the previous frames, one point each, then the frame itself.
    TrailStore trails(o.trails);
    SnapshotFrame frame;
    const std::size_t first = o.trails > 0 && frame_index >= o.trails - 1 ? frame_index - (o.trails - 1) : 0;
    source.seek(first);
    for (std::size_t k = first; k <= frame_index; ++k) {
        if (!source.next(frame)) throw IoError("snapshot file ended early: " + o.input.string());
        trails.update(frame.bodies);
    }

    Camera base;
    base.yaw = o.yaw;
    base.pitch = o.pitch;
    base.fov_y = o.fov_y;
    base.orthographic = o.orthographic;
    Camera camera = auto_frame(frame.bodies, static_cast<double>(o.width) / o.height, base);
    camera.distance /= o.zoom;
    if (o.target != TargetMode::CenterOfMass) {
        camera.target = resolve_target(frame.bodies, o.target, o.target_id);
    }

    SceneOptions scene_options;
    scene_options.width = o.width;
    scene_options.height = o.height;
    scene_options.min_pixels = o.min_pixels;
    scene_options.lensing = o.lensing;
    Scene scene;
    build_scene(frame.bodies, camera, scene_options, scene);
    build_trails(trails, camera, scene_options, scene);

    Image image;
    SoftRenderer renderer;
    renderer.render(scene, image, o.threads);
    return image;
}

}  // namespace eh::view
