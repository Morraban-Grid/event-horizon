#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/bodies.hpp"
#include "view/camera.hpp"

namespace eh::view {

struct SceneOptions {
    int width = 1280;
    int height = 720;
    double min_pixels = 2.0;  ///< smallest sprite radius in pixels (spec 004 R6)
    /// The screen-space lensing offset around black holes (spec 004 R8).
    bool lensing = true;
    /// Above this many visible bodies the scene switches to single-pixel points and has
    /// no trails (spec 004 R9).
    std::size_t lod_threshold = 20000;
};

/// Colour of every body of the frame as build_scene would give it (black holes black).
/// Used by the trails so a trail has the colour of its body.
void body_colors(const Bodies& bodies, std::vector<std::uint32_t>& out);

/// Packs 8-bit channels as `r | g << 8 | b << 16 | a << 24`.
constexpr std::uint32_t pack_rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
    return static_cast<std::uint32_t>(r) | static_cast<std::uint32_t>(g) << 8 |
           static_cast<std::uint32_t>(b) << 16 | static_cast<std::uint32_t>(a) << 24;
}

/// Colour of an ordinary body by mass (spec 004 R6, section 8: a stellar-temperature
/// palette). `t` in [0, 1] is the position of log(mass) between the lightest and the
/// heaviest positive mass of the frame; the ramp runs through three stops:
///   t = 0    (255, 120,  80)  red-orange, light bodies
///   t = 0.5  (255, 244, 214)  warm white
///   t = 1    (155, 190, 255)  blue-white, heavy bodies
std::uint32_t mass_color(double t);

/// What to draw for one frame, as struct-of-arrays so that every renderer reads the same
/// data (spec 004 plan, decision 2). Sprites are ordered far to near (painter's order),
/// ties by id. The vectors keep their capacity between frames.
struct Scene {
    std::vector<std::uint32_t> body;   ///< index into the frame's bodies
    std::vector<std::uint32_t> id;
    std::vector<std::uint8_t> kind;    ///< BodyKind
    std::vector<double> x, y;          ///< centre in pixels (y down)
    std::vector<double> depth;         ///< distance along the view axis
    std::vector<double> radius_px;     ///< drawn radius in pixels, at least min_pixels
    std::vector<std::uint32_t> color;  ///< packed RGBA; black holes are black
    /// Trail segments in pixels, oldest first within a trail (filled by build_trails).
    std::vector<double> seg_x0, seg_y0, seg_x1, seg_y1;
    std::vector<double> seg_alpha;
    std::vector<std::uint32_t> seg_color;
    int width = 0;
    int height = 0;
    /// Level of detail: ordinary sprites are single pixels, added to the image, with no
    /// glow and no trails. Black holes are still drawn in full.
    bool points = false;

    /// The black holes that bend light in this scene (empty with lensing off).
    struct Lens {
        double x, y, depth, radius_px;
    };
    std::vector<Lens> lenses;

    std::size_t size() const { return id.size(); }
    void clear();

    /// Scratch for build_scene, kept to avoid allocating every frame.
    struct Candidate {
        std::uint32_t body;
        std::uint32_t id;
        double x, y, depth, radius_px;
    };
    std::vector<Candidate> candidates;
};

/// Builds the scene: culls bodies behind the camera or fully outside the image, sizes
/// and colours the sprites and orders them. Pure function of its inputs (spec 004 N2);
/// reuses `out`'s storage.
void build_scene(const Bodies& bodies, const Camera& camera, const SceneOptions& options, Scene& out);

/// Moves a projected point at `depth` to where the scene's lenses make it appear (spec 004
/// R8): a point behind a black hole and within 8 of its radii on screen is pushed away
/// from it by `r^2 / d` pixels, at most `r`. Sprites and trails both go through this, so a
/// star stays on its trail. An artistic effect, not general relativity.
void lens_point(const Scene& scene, double depth, double& x, double& y);

/// The body under the pixel `(px, py)`: the sprite whose centre is nearest to it among
/// those whose disc contains it, ties by smaller id (spec 004 R12). Empty for empty space.
std::optional<std::uint32_t> pick(const Scene& scene, double px, double py);

}  // namespace eh::view
