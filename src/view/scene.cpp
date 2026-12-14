#include "view/scene.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/error.hpp"

namespace eh::view {

namespace {

std::uint8_t lerp8(double a, double b, double t) {
    return static_cast<std::uint8_t>(std::lround(a + (b - a) * t));
}

}  // namespace

std::uint32_t mass_color(double t) {
    t = std::clamp(t, 0.0, 1.0);
    if (t < 0.5) {
        const double u = t / 0.5;
        return pack_rgba(lerp8(255, 255, u), lerp8(120, 244, u), lerp8(80, 214, u));
    }
    const double u = (t - 0.5) / 0.5;
    return pack_rgba(lerp8(255, 155, u), lerp8(244, 190, u), lerp8(214, 255, u));
}

void Scene::clear() {
    body.clear();
    id.clear();
    kind.clear();
    x.clear();
    y.clear();
    depth.clear();
    radius_px.clear();
    color.clear();
}

void build_scene(const Bodies& bodies, const Camera& camera, const SceneOptions& options, Scene& out) {
    if (options.width <= 0 || options.height <= 0) throw ValidationError("image size must be positive");
    if (!(options.min_pixels >= 0.0)) throw ValidationError("min_pixels must not be negative");
    out.clear();
    out.width = options.width;
    out.height = options.height;
    const std::size_t n = bodies.size();
    if (n == 0) return;

    // Colour scale: log of the lightest and heaviest positive mass of this frame.
    double lo = std::numeric_limits<double>::infinity();
    double hi = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        const double m = bodies.mass(i);
        if (m > 0.0) {
            lo = std::min(lo, m);
            hi = std::max(hi, m);
        }
    }
    const double span = hi > lo ? std::log(hi / lo) : 0.0;

    const double w = static_cast<double>(options.width);
    const double h = static_cast<double>(options.height);
    out.candidates.clear();
    for (std::size_t i = 0; i < n; ++i) {
        const Projected p = project(camera, bodies.position(i), options.width, options.height);
        if (!p.in_front) continue;
        const double r = std::max(options.min_pixels, bodies.radius(i) * p.scale);
        if (p.x + r < 0.0 || p.x - r > w || p.y + r < 0.0 || p.y - r > h) continue;
        out.candidates.push_back({static_cast<std::uint32_t>(i), bodies.id(i), p.x, p.y, p.depth, r});
    }

    // Far to near, ties by id (ids are unique, so the order is total and deterministic).
    std::sort(out.candidates.begin(), out.candidates.end(), [](const auto& a, const auto& b) {
        if (a.depth != b.depth) return a.depth > b.depth;
        return a.id < b.id;
    });

    for (const Scene::Candidate& c : out.candidates) {
        out.body.push_back(c.body);
        out.id.push_back(c.id);
        out.kind.push_back(static_cast<std::uint8_t>(bodies.kind(c.body)));
        out.x.push_back(c.x);
        out.y.push_back(c.y);
        out.depth.push_back(c.depth);
        out.radius_px.push_back(c.radius_px);
        if (bodies.is_black_hole(c.body)) {
            out.color.push_back(pack_rgba(0, 0, 0));
        } else {
            const double m = bodies.mass(c.body);
            const double t = m <= 0.0 ? 0.0 : span > 0.0 ? std::log(m / lo) / span : 0.5;
            out.color.push_back(mass_color(t));
        }
    }
}

std::optional<std::uint32_t> pick(const Scene& scene, double px, double py) {
    std::optional<std::uint32_t> best;
    double best_d2 = std::numeric_limits<double>::infinity();
    for (std::size_t k = 0; k < scene.size(); ++k) {
        const double dx = scene.x[k] - px;
        const double dy = scene.y[k] - py;
        const double d2 = dx * dx + dy * dy;
        if (d2 > scene.radius_px[k] * scene.radius_px[k]) continue;
        if (d2 < best_d2 || (d2 == best_d2 && scene.id[k] < *best)) {
            best = scene.id[k];
            best_d2 = d2;
        }
    }
    return best;
}

}  // namespace eh::view
