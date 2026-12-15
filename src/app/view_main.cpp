// event-horizon-view: the viewer executable (spec 004). This file holds the commands that
// need no graphics (screenshot); the interactive commands arrive with milestone 3.

#include <iostream>
#include <string>

#include <CLI/CLI.hpp>

#include "core/error.hpp"
#include "view/png.hpp"
#include "view/screenshot.hpp"

#ifndef EH_VERSION
#define EH_VERSION "unknown"
#endif

namespace {

struct ShotArgs {
    eh::view::ScreenshotOptions options;
    std::string size = "1280x720";
    std::string target = "com";
    long long frame = -1;
    double time = 0.0;
    bool has_time = false;
    long long trails = 0;
    std::string out = "screenshot.png";
};

void parse_target(const std::string& text, eh::view::ScreenshotOptions& o) {
    if (text == "origin") o.target = eh::view::TargetMode::Origin;
    else if (text == "com") o.target = eh::view::TargetMode::CenterOfMass;
    else if (text == "massive") o.target = eh::view::TargetMode::MostMassive;
    else if (text.rfind("id:", 0) == 0) {
        try {
            std::size_t used = 0;
            const unsigned long id = std::stoul(text.substr(3), &used);
            if (used != text.size() - 3) throw std::invalid_argument("x");
            o.target = eh::view::TargetMode::BodyId;
            o.target_id = static_cast<std::uint32_t>(id);
        } catch (const std::logic_error&) {
            throw eh::ValidationError("--target '" + text + "': expected id:N with N a body id");
        }
    } else {
        throw eh::ValidationError("--target '" + text + "': expected origin, com, massive or id:N");
    }
}

int screenshot_command(ShotArgs& a) {
    eh::view::parse_size(a.size, a.options.width, a.options.height);
    parse_target(a.target, a.options);
    if (a.frame >= 0) a.options.frame = static_cast<std::size_t>(a.frame);
    if (a.has_time) a.options.time = a.time;
    a.options.trails = static_cast<std::size_t>(a.trails);
    const eh::view::Image image = eh::view::render_screenshot(a.options);
    eh::view::write_png(a.out, image);
    std::cout << "wrote " << a.out << " (" << image.width << "x" << image.height << ")\n";
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    CLI::App app{"Event Horizon viewer"};
    app.set_version_flag("--version", EH_VERSION);
    app.require_subcommand(1);

    ShotArgs shot;
    CLI::App* sc = app.add_subcommand("screenshot", "Render one frame of a snapshot file to a PNG (no GPU needed)");
    sc->add_option("snapshots", shot.options.input, "Binary snapshot file (.ehs)")->required();
    sc->add_option("--frame", shot.frame, "Frame index (default 0)")->check(CLI::NonNegativeNumber);
    sc->add_option("--time", shot.time, "Use the frame nearest to this time")->each([&](const std::string&) { shot.has_time = true; });
    sc->add_option("-o,--out", shot.out, "Output PNG")->capture_default_str();
    sc->add_option("--size", shot.size, "Image size WIDTHxHEIGHT")->capture_default_str();
    sc->add_option("--yaw", shot.options.yaw, "Camera yaw in radians")->capture_default_str();
    sc->add_option("--pitch", shot.options.pitch, "Camera pitch in radians")->capture_default_str();
    sc->add_option("--zoom", shot.options.zoom, "Zoom factor on the auto-framing (>1 closer)")->capture_default_str();
    sc->add_option("--fov", shot.options.fov_y, "Vertical field of view in radians")->capture_default_str();
    sc->add_option("--target", shot.target, "Camera target: origin, com, massive or id:N")->capture_default_str();
    sc->add_flag("--ortho", shot.options.orthographic, "Orthographic projection");
    sc->add_option("--trails", shot.trails, "Trail length in frames (0 = none)")
        ->check(CLI::NonNegativeNumber)->capture_default_str();
    sc->add_flag("!--no-lensing", shot.options.lensing, "Disable the black-hole lensing effect");
    sc->add_option("--threads", shot.options.threads, "Threads (0 = OpenMP default)")
        ->check(CLI::NonNegativeNumber);

    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    }
    try {
        return screenshot_command(shot);
    } catch (const eh::Error& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
}
