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

namespace {

struct MassScale {
    double lo = std::numeric_limits<double>::infinity();
    double span = 0.0;
};

MassScale mass_scale(const Bodies& bodies) {
    MassScale s;
    double hi = 0.0;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const double m = bodies.mass(i);
        if (m > 0.0) {
            s.lo = std::min(s.lo, m);
            hi = std::max(hi, m);
        }
    }
    s.span = hi > s.lo ? std::log(hi / s.lo) : 0.0;
    return s;
}

std::uint32_t body_color(const Bodies& bodies, std::size_t i, const MassScale& s) {
    if (bodies.is_black_hole(i)) return pack_rgba(0, 0, 0);
    const double m = bodies.mass(i);
    const double t = m <= 0.0 ? 0.0 : s.span > 0.0 ? std::log(m / s.lo) / s.span : 0.5;
    return mass_color(t);
}

}  // namespace

void body_colors(const Bodies& bodies, std::vector<std::uint32_t>& out) {
    const MassScale s = mass_scale(bodies);
    out.resize(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) out[i] = body_color(bodies, i, s);
}

void Scene::clear() {
    seg_x0.clear();
    seg_y0.clear();
    seg_x1.clear();
    seg_y1.clear();
    seg_alpha.clear();
    seg_color.clear();
    body.clear();
    id.clear();
    kind.clear();
    x.clear();
    y.clear();
    depth.clear();
    radius_px.clear();
    color.clear();
    lenses.clear();
    points = false;
}

void lens_point(const Scene& scene, double depth, double& x, double& y) {
    for (const Scene::Lens& lens : scene.lenses) {
        if (depth < lens.depth) continue;  // in front of the hole: not lensed
        const double dx = x - lens.x;
        const double dy = y - lens.y;
        const double d = std::sqrt(dx * dx + dy * dy);
        if (d >= 8.0 * lens.radius_px || d == 0.0) continue;
        const double shift = std::min(lens.radius_px * lens.radius_px / d, lens.radius_px);
        x += dx / d * shift;
        y += dy / d * shift;
    }
}

void build_scene(const Bodies& bodies, const Camera& camera, const SceneOptions& options, Scene& out) {
    if (options.width <= 0 || options.height <= 0) throw ValidationError("image size must be positive");
    if (!(options.min_pixels >= 0.0)) throw ValidationError("min_pixels must not be negative");
    out.clear();
    out.width = options.width;
    out.height = options.height;
    const std::size_t n = bodies.size();
    if (n == 0) return;

    const MassScale scale = mass_scale(bodies);

    const double w = static_cast<double>(options.width);
    const double h = static_cast<double>(options.height);
    const ProjectionView view = make_view(camera, options.width, options.height);
    out.candidates.clear();
    for (std::size_t i = 0; i < n; ++i) {
        const Projected p = project(view, bodies.position(i));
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
        out.color.push_back(body_color(bodies, c.body, scale));
    }

    out.points = out.size() > options.lod_threshold;
    if (options.lensing) {
        constexpr auto kHole = static_cast<std::uint8_t>(BodyKind::BlackHole);
        for (std::size_t k = 0; k < out.size(); ++k) {
            if (out.kind[k] == kHole) out.lenses.push_back({out.x[k], out.y[k], out.depth[k], out.radius_px[k]});
        }
        for (std::size_t k = 0; k < out.size(); ++k) {
            if (out.kind[k] != kHole) lens_point(out, out.depth[k], out.x[k], out.y[k]);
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
