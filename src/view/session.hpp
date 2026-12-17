#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>

#include "view/camera.hpp"
#include "view/diagnostics_log.hpp"
#include "view/frame_source.hpp"
#include "view/image.hpp"
#include "view/live_source.hpp"
#include "view/playback.hpp"
#include "view/scene.hpp"
#include "view/soft_renderer.hpp"
#include "view/trails.hpp"

namespace eh::view {

/// What a key press can do.
enum class Action {
    TogglePlay, Step, Faster, Slower, Restart, Reframe, ToggleOrthographic,
    TargetOrigin, TargetCenterOfMass, TargetMostMassive, FollowSelected,
    ToggleTrails, ToggleLensing, SaveScreenshot, ToggleHelp, Quit,
};

struct KeyBinding {
    Action action;
    const char* key;          ///< name of the key, as shown to the user
    const char* description;
};

/// The one table of keyboard bindings: the window, `--help` and the help overlay all
/// read it (spec 004 R13).
std::span<const KeyBinding> key_bindings();
/// The key and mouse help as plain text.
std::string controls_help();

/// Trail length of the viewer, in snapshot frames, and the body count above which trails
/// start switched off (spec 004 R7).
inline constexpr std::size_t kViewerTrailLength = 200;
inline constexpr std::size_t kViewerTrailMaxBodies = 2000;

/// The body the user clicked on (spec 004 R12).
struct SelectionInfo {
    std::uint32_t id;
    BodyKind kind;
    double mass, radius, speed, distance_to_target;
};

/// Everything the HUD shows (spec 004 R11), as plain values.
struct HudModel {
    std::uint64_t step = 0;
    double time = 0.0;
    std::size_t bodies = 0;
    std::size_t frame = 0, frame_count = 0;
    bool playing = false;
    double speed = 1.0;
    std::string target;
    bool trails = false;
    bool lensing = true;
    bool points = false;      ///< level of detail is active
    bool black_hole = false;  ///< a black hole is on screen
    bool has_diagnostics = false;
    std::uint64_t merges = 0;
    double energy_drift = 0.0;
    std::optional<double> d_over_rs, v_over_c;
    bool d_over_rs_bad = false, v_over_c_bad = false;  ///< outside the 1PN range: shown red
    std::optional<SelectionInfo> selected;
    std::string warning;  ///< e.g. an unreadable diagnostics file
    bool live = false;
    std::string simulation;  ///< live only: running, paused, finished or failed
};

/// The state of an interactive replay or live view, without any window or graphics API: the loaded
/// frame, playback, camera, follow target and selection. The window layer feeds it input
/// and draws `scene()`.
///
/// All sizes and pointer coordinates are in framebuffer pixels, y down.
class Session {
public:
    /// Opens a snapshot file and, if present, the `diagnostics.csv` in the same directory.
    /// Shows frame 0, auto-framed. Throws IoError / ValidationError for a bad file.
    Session(const std::filesystem::path& snapshots, int width, int height);

    /// Watches a live run, showing its initial state until start() is called. With
    /// `pause_sim`, pausing also holds the simulation thread (spec 004 R10). Destroying
    /// the session stops the run.
    Session(std::unique_ptr<LiveSource> live, bool pause_sim, int width, int height);

    /// Starts the simulation of a live session; does nothing for a replay.
    void start();
    /// Stops the simulation of a live session and waits for its files to be closed.
    /// Throws eh::Error if the run failed.
    void finish();

    /// New framebuffer size; `pixel_scale` is framebuffer pixels per logical pixel (high
    /// DPI), which scales the minimum sprite size. Non-positive sizes (a minimised
    /// window) are ignored.
    void resize(int width, int height, double pixel_scale = 1.0);

    /// Advances playback by `dt` seconds, loads the frame to show and rebuilds the scene.
    void update(double dt);

    /// Performs an action. SaveScreenshot and Quit only raise a request for the window
    /// layer to act on.
    void apply(Action action);
    bool quit_requested() const { return quit_; }
    /// True once per SaveScreenshot action.
    bool take_screenshot_request();
    bool help_visible() const { return help_; }

    void orbit_drag(double dx, double dy);
    void pan_drag(double dx, double dy);
    void scroll(double notches);  ///< positive moves closer
    /// Selects the body under the pointer, or clears the selection in empty space.
    void click(double x, double y);
    void seek(std::size_t frame);
    void set_speed(double speed) { playback_.set_speed(speed); }

    const Scene& scene() const { return scene_; }
    const Camera& camera() const { return camera_; }
    const SnapshotFrame& frame() const { return frame_; }
    HudModel hud() const;

    /// The current view drawn by the software renderer (spec 004 R16).
    Image render_image();

private:
    void load(std::size_t index);
    void apply_live(Action action);
    void take_live_frame();
    /// Loads frame `index` with the trails it has when reached from the frames before it.
    void reload_with_trails(std::size_t index);
    void rebuild();
    void set_target(TargetMode mode, std::uint32_t id = 0);

    std::optional<ReplaySource> source_;  // exactly one of source_ and live_ is set
    std::unique_ptr<LiveSource> live_;
    bool pause_sim_ = false;
    bool display_paused_ = false;
    bool step_pending_ = false;
    Playback playback_;
    DiagnosticsLog diagnostics_;
    std::string warning_;
    SnapshotFrame frame_;
    std::size_t loaded_ = 0;
    int width_, height_;
    SceneOptions options_;
    Camera camera_;
    TargetMode mode_ = TargetMode::CenterOfMass;
    std::uint32_t follow_id_ = 0;
    bool fell_back_ = false;
    Vec3 pan_;  // user offset from the followed point
    std::optional<std::uint32_t> selected_;
    Scene scene_;
    TrailStore trails_{kViewerTrailLength};
    bool trails_on_ = false;
    SoftRenderer renderer_;
    bool quit_ = false, screenshot_ = false, help_ = false;
};

/// First path of the form `<dir>/event-horizon-<step>.png`, `...-<step>-2.png`, ... that
/// does not exist yet, so saving a screenshot never overwrites a file.
std::filesystem::path unused_screenshot_path(const std::filesystem::path& dir, std::uint64_t step);

}  // namespace eh::view
