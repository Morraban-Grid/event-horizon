// event-horizon-view: the viewer executable (spec 004). `screenshot` always works; `replay`
// and `run` need a build with the OpenGL layer (EH_BUILD_VIEWER) and a display.

#include <iostream>
#include <string>

#include <CLI/CLI.hpp>

#include "core/error.hpp"
#include "view/png.hpp"
#include "view/screenshot.hpp"
#include "view/session.hpp"
#ifdef EH_VIEW_HAS_GL
#include "view/gl/viewer_app.hpp"
#endif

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

struct ReplayArgs {
    std::string input;
    std::string size = "1280x720";
    int max_frames = 0;
    std::string capture;
};

int replay_command(const ReplayArgs& a) {
#ifdef EH_VIEW_HAS_GL
    eh::view::gl::ReplayOptions options;
    options.input = a.input;
    eh::view::parse_size(a.size, options.width, options.height);
    options.max_frames = a.max_frames;
    options.capture = a.capture;
    eh::view::gl::run_replay(options);
    return 0;
#else
    (void)a;
    throw eh::Error(
        "this build has no interactive viewer (configure with -DEH_BUILD_VIEWER=ON). "
        "`event-horizon-view screenshot` renders to a PNG without it");
#endif
}

struct LiveArgs {
    std::string scenario;
    std::string out = "output";
    std::string size = "1280x720";
    int threads = -1;
    bool pause_sim = false;
    int max_frames = 0;
    std::string capture;
};

int run_command(const LiveArgs& a) {
#ifdef EH_VIEW_HAS_GL
    eh::view::gl::LiveOptions options;
    options.scenario = a.scenario;
    options.output_dir = a.out;
    options.threads = a.threads;
    options.pause_sim = a.pause_sim;
    eh::view::parse_size(a.size, options.width, options.height);
    options.max_frames = a.max_frames;
    options.capture = a.capture;
    eh::view::gl::run_live(options);
    return 0;
#else
    (void)a;
    throw eh::Error(
        "this build has no interactive viewer (configure with -DEH_BUILD_VIEWER=ON). "
        "Run the scenario with `event-horizon run` and render it with `event-horizon-view screenshot`");
#endif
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

    ReplayArgs replay;
    CLI::App* rp = app.add_subcommand("replay", "Play a snapshot file in a window");
    rp->add_option("snapshots", replay.input, "Binary snapshot file (.ehs)")->required();
    rp->add_option("--size", replay.size, "Window size WIDTHxHEIGHT")->capture_default_str();
    rp->add_option("--exit-after", replay.max_frames, "Close after N displayed frames (for automated checks)")
        ->check(CLI::NonNegativeNumber)->group("");
    rp->add_option("--capture", replay.capture, "Save the last displayed frame as a PNG (with --exit-after)")
        ->group("");
    rp->footer(eh::view::controls_help());

    LiveArgs live;
    CLI::App* rn = app.add_subcommand("run", "Run a scenario and watch it in a window");
    rn->add_option("scenario", live.scenario, "Path to a scenario TOML file")->required();
    rn->add_option("--out", live.out, "Output directory")->capture_default_str();
    rn->add_option("--threads", live.threads, "Number of threads (0 = OpenMP default)")
        ->check(CLI::NonNegativeNumber);
    rn->add_option("--size", live.size, "Window size WIDTHxHEIGHT")->capture_default_str();
    rn->add_flag("--pause-sim", live.pause_sim, "Pausing the view also pauses the simulation");
    rn->add_option("--exit-after", live.max_frames, "Close after N displayed frames (for automated checks)")
        ->check(CLI::NonNegativeNumber)->group("");
    rn->add_option("--capture", live.capture, "Save the last displayed frame as a PNG (with --exit-after)")
        ->group("");
    rn->footer(eh::view::controls_help());

    try {
        app.parse(argc, argv);
    } catch (const CLI::ParseError& e) {
        return app.exit(e);
    }
    try {
        if (rn->parsed()) return run_command(live);
        return rp->parsed() ? replay_command(replay) : screenshot_command(shot);
    } catch (const eh::Error& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
}
