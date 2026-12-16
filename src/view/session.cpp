#include "view/session.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include "core/error.hpp"
#include "physics/diagnostics.hpp"

namespace eh::view {

namespace {

constexpr double kOrbitRadiansPerPixel = 0.005;
constexpr double kZoomPerNotch = 0.9;

constexpr std::array<KeyBinding, 16> kBindings{{
    {Action::TogglePlay, "Space", "play / pause (at the end: play again)"},
    {Action::Step, "Right", "pause and step one frame"},
    {Action::Faster, "Up", "double the playback speed"},
    {Action::Slower, "Down", "halve the playback speed"},
    {Action::Restart, "Home", "back to the first frame"},
    {Action::Reframe, "F", "frame all bodies"},
    {Action::ToggleOrthographic, "O", "perspective / orthographic"},
    {Action::TargetOrigin, "1", "look at the origin"},
    {Action::TargetCenterOfMass, "2", "follow the centre of mass"},
    {Action::TargetMostMassive, "3", "follow the most massive body"},
    {Action::FollowSelected, "4", "follow the selected body"},
    {Action::ToggleTrails, "T", "show / hide trails"},
    {Action::ToggleLensing, "L", "black-hole lensing on / off"},
    {Action::SaveScreenshot, "S", "save the view as a PNG"},
    {Action::ToggleHelp, "H", "show / hide this help"},
    {Action::Quit, "Escape", "quit"},
}};

}  // namespace

std::span<const KeyBinding> key_bindings() { return kBindings; }

std::string controls_help() {
    std::string out = "Keys:\n";
    for (const KeyBinding& b : kBindings) {
        std::string key = b.key;
        key.resize(8, ' ');
        out += "  " + key + b.description + '\n';
    }
    out += "Mouse:\n"
           "  left drag   orbit\n"
           "  right drag  pan\n"
           "  wheel       zoom\n"
           "  left click  select a body\n";
    return out;
}

Session::Session(const std::filesystem::path& snapshots, int width, int height)
    : source_(snapshots), playback_(source_.frame_count()), width_(width), height_(height) {
    if (width <= 0 || height <= 0) throw ValidationError("--size: the window size must be positive");
    const std::filesystem::path csv = snapshots.parent_path() / "diagnostics.csv";
    if (std::filesystem::exists(csv)) {
        // The HUD is a convenience: a bad CSV must not stop the replay.
        try {
            diagnostics_ = DiagnosticsLog::load(csv);
        } catch (const IoError& e) {
            warning_ = e.what();
        }
    }
    source_.next(frame_);
    trails_on_ = frame_.bodies.size() <= kViewerTrailMaxBodies;
    if (trails_on_) trails_.update(frame_.bodies);
    options_.width = width_;
    options_.height = height_;
    camera_ = auto_frame(frame_.bodies, static_cast<double>(width_) / height_, camera_);
    rebuild();
}

void Session::resize(int width, int height, double pixel_scale) {
    if (width <= 0 || height <= 0) return;
    width_ = options_.width = width;
    height_ = options_.height = height;
    options_.min_pixels = SceneOptions{}.min_pixels * (pixel_scale > 0.0 ? pixel_scale : 1.0);
    rebuild();
}

void Session::load(std::size_t index) {
    if (index == loaded_) return;
    if (!trails_on_) {
        source_.seek(index);
        if (!source_.next(frame_)) throw IoError("snapshot file ended early");
    } else if (index > loaded_ && index - loaded_ < kViewerTrailLength) {
        // Playing forwards: every frame in between is a point of the trails, also the
        // ones that a high playback speed does not display.
        source_.seek(loaded_ + 1);
        for (std::size_t k = loaded_ + 1; k <= index; ++k) {
            if (!source_.next(frame_)) throw IoError("snapshot file ended early");
            trails_.update(frame_.bodies);
        }
    } else {
        reload_with_trails(index);
    }
    loaded_ = index;
}

void Session::reload_with_trails(std::size_t index) {
    trails_.clear();
    const std::size_t first = index + 1 > kViewerTrailLength ? index + 1 - kViewerTrailLength : 0;
    source_.seek(first);
    for (std::size_t k = first; k <= index; ++k) {
        if (!source_.next(frame_)) throw IoError("snapshot file ended early");
        trails_.update(frame_.bodies);
    }
    loaded_ = index;
}

void Session::rebuild() {
    camera_.target = resolve_target(frame_.bodies, mode_, follow_id_, &fell_back_) + pan_;
    if (selected_) {
        const auto& ids = frame_.bodies.ids();
        if (std::find(ids.begin(), ids.end(), *selected_) == ids.end()) selected_.reset();
    }
    build_scene(frame_.bodies, camera_, options_, scene_);
    if (trails_on_) build_trails(trails_, camera_, options_, scene_);
}

void Session::update(double dt) {
    playback_.advance(dt);
    load(playback_.frame_index());
    rebuild();
}

void Session::set_target(TargetMode mode, std::uint32_t id) {
    mode_ = mode;
    follow_id_ = id;
    pan_ = {};
}

void Session::apply(Action action) {
    switch (action) {
        case Action::TogglePlay:
            if (playback_.ended()) playback_.restart();
            else playback_.toggle();
            break;
        case Action::Step: playback_.step(); break;
        case Action::Faster: playback_.faster(); break;
        case Action::Slower: playback_.slower(); break;
        case Action::Restart: playback_.restart(); break;
        case Action::Reframe:
            set_target(TargetMode::CenterOfMass);
            camera_ = auto_frame(frame_.bodies, static_cast<double>(width_) / height_, camera_);
            break;
        case Action::ToggleOrthographic: camera_.orthographic = !camera_.orthographic; break;
        case Action::TargetOrigin: set_target(TargetMode::Origin); break;
        case Action::TargetCenterOfMass: set_target(TargetMode::CenterOfMass); break;
        case Action::TargetMostMassive: set_target(TargetMode::MostMassive); break;
        case Action::FollowSelected:
            if (selected_) set_target(TargetMode::BodyId, *selected_);
            break;
        case Action::ToggleTrails:
            trails_on_ = !trails_on_;
            if (trails_on_) reload_with_trails(loaded_);
            else trails_.clear();
            break;
        case Action::ToggleLensing: options_.lensing = !options_.lensing; break;
        case Action::SaveScreenshot: screenshot_ = true; break;
        case Action::ToggleHelp: help_ = !help_; break;
        case Action::Quit: quit_ = true; break;
    }
    update(0.0);
}

bool Session::take_screenshot_request() {
    const bool requested = screenshot_;
    screenshot_ = false;
    return requested;
}

void Session::orbit_drag(double dx, double dy) {
    camera_.orbit(-dx * kOrbitRadiansPerPixel, dy * kOrbitRadiansPerPixel);
    rebuild();
}

void Session::pan_drag(double dx, double dy) {
    // World units per pixel at the target, so the point under the pointer follows it.
    const double units = camera_.distance * std::tan(0.5 * camera_.fov_y) / (0.5 * height_);
    Vec3 forward, right, up;
    camera_.basis(forward, right, up);
    pan_ += -dx * units * right + dy * units * up;
    rebuild();
}

void Session::scroll(double notches) {
    camera_.zoom(std::pow(kZoomPerNotch, notches));
    rebuild();
}

void Session::click(double x, double y) {
    selected_ = pick(scene_, x, y);
}

void Session::seek(std::size_t frame) {
    playback_.seek(frame);
    update(0.0);
}

HudModel Session::hud() const {
    HudModel h;
    h.step = frame_.step;
    h.time = frame_.time;
    h.bodies = frame_.bodies.size();
    h.frame = loaded_;
    h.frame_count = source_.frame_count();
    h.playing = playback_.playing();
    h.speed = playback_.speed();
    h.warning = warning_;
    h.trails = trails_on_;
    h.lensing = options_.lensing;
    h.points = scene_.points;
    h.black_hole = std::find(scene_.kind.begin(), scene_.kind.end(),
                             static_cast<std::uint8_t>(BodyKind::BlackHole)) != scene_.kind.end();
    switch (mode_) {
        case TargetMode::Origin: h.target = "origin"; break;
        case TargetMode::CenterOfMass: h.target = "centre of mass"; break;
        case TargetMode::MostMassive: h.target = "most massive body"; break;
        case TargetMode::BodyId:
            h.target = "body " + std::to_string(follow_id_) + (fell_back_ ? " (gone: centre of mass)" : "");
            break;
    }
    if (const DiagnosticsRow* row = diagnostics_.at(frame_.step)) {
        h.has_diagnostics = true;
        h.merges = diagnostics_.merges_at(frame_.step);
        h.energy_drift = row->energy_drift;
        h.d_over_rs = row->d_over_rs;
        h.v_over_c = row->v_over_c;
        h.d_over_rs_bad = row->d_over_rs && *row->d_over_rs < kMinDistanceOverHorizon;
        h.v_over_c_bad = row->v_over_c && *row->v_over_c > kMaxSpeedOverC;
    }
    if (selected_) {
        const Bodies& b = frame_.bodies;
        for (std::size_t i = 0; i < b.size(); ++i) {
            if (b.id(i) != *selected_) continue;
            h.selected = SelectionInfo{b.id(i), b.kind(i), b.mass(i), b.radius(i), norm(b.velocity(i)),
                                       norm(b.position(i) - camera_.target)};
            break;
        }
    }
    return h;
}

Image Session::render_image() {
    Image image;
    renderer_.render(scene_, image);
    return image;
}

std::filesystem::path unused_screenshot_path(const std::filesystem::path& dir, std::uint64_t step) {
    const std::string stem = "event-horizon-" + std::to_string(step);
    std::filesystem::path path = dir / (stem + ".png");
    for (int n = 2; std::filesystem::exists(path); ++n) path = dir / (stem + "-" + std::to_string(n) + ".png");
    return path;
}

}  // namespace eh::view
