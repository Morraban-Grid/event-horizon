#include "view/soft_renderer.hpp"

#include <algorithm>
#include <cmath>

#include "core/parallel.hpp"

namespace eh::view {

namespace {

constexpr float kBackground[3] = {0.02f, 0.025f, 0.05f};
constexpr float kGlowStrength = 0.30f;
constexpr float kHaloStrength = 0.25f;
constexpr float kRingStrength = 0.9f;
constexpr float kRingColor[3] = {1.0f, 0.92f, 0.78f};
constexpr float kHaloColor[3] = {1.0f, 0.75f, 0.43f};
constexpr float kInv255 = 1.0f / 255.0f;

struct Rgb {
    float r, g, b;
};

Rgb unpack(std::uint32_t c) {
    return {static_cast<float>(c & 255u) * kInv255, static_cast<float>((c >> 8) & 255u) * kInv255,
            static_cast<float>((c >> 16) & 255u) * kInv255};
}

/// A band of rows [y0, y1) of the image.
struct Band {
    float* accum;  // the whole buffer
    int width;
    int y0, y1;

    float* at(int x, int y) const { return accum + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 3; }
};

struct Box {
    int x0, x1, y0, y1;  // half open
    bool empty() const { return x0 >= x1 || y0 >= y1; }
};

Box clip_box(const Band& b, double cx, double cy, double radius) {
    Box box;
    box.x0 = std::max(0, static_cast<int>(std::floor(cx - radius)));
    box.x1 = std::min(b.width, static_cast<int>(std::ceil(cx + radius)) + 1);
    box.y0 = std::max(b.y0, static_cast<int>(std::floor(cy - radius)));
    box.y1 = std::min(b.y1, static_cast<int>(std::ceil(cy + radius)) + 1);
    return box;
}

bool finite(double v) { return std::isfinite(v) && std::fabs(v) < 1e9; }

void add_glow(const Band& band, double cx, double cy, double r, Rgb c) {
    const double reach = std::min(3.0 * r, r + 16.0);
    const Box box = clip_box(band, cx, cy, reach);
    if (box.empty()) return;
    const float inv = static_cast<float>(1.0 / reach);
    for (int y = box.y0; y < box.y1; ++y) {
        const double dy = (y + 0.5) - cy;
        for (int x = box.x0; x < box.x1; ++x) {
            const double dx = (x + 0.5) - cx;
            const float d = static_cast<float>(std::sqrt(dx * dx + dy * dy));
            const float u = 1.0f - d * inv;
            if (u <= 0.0f) continue;
            const float k = kGlowStrength * u * u;
            float* p = band.at(x, y);
            p[0] += c.r * k;
            p[1] += c.g * k;
            p[2] += c.b * k;
        }
    }
}

void draw_disc(const Band& band, double cx, double cy, double r, Rgb c) {
    const Box box = clip_box(band, cx, cy, r + 1.0);
    if (box.empty()) return;
    for (int y = box.y0; y < box.y1; ++y) {
        const double dy = (y + 0.5) - cy;
        for (int x = box.x0; x < box.x1; ++x) {
            const double dx = (x + 0.5) - cx;
            const double cov_d = r + 0.5 - std::sqrt(dx * dx + dy * dy);
            if (cov_d <= 0.0) continue;
            const float cov = static_cast<float>(std::min(cov_d, 1.0));
            float* p = band.at(x, y);
            p[0] = p[0] * (1.0f - cov) + c.r * cov;
            p[1] = p[1] * (1.0f - cov) + c.g * cov;
            p[2] = p[2] * (1.0f - cov) + c.b * cov;
        }
    }
}

void draw_black_hole(const Band& band, double cx, double cy, double r) {
    const double ring_w = std::max(1.5, 0.3 * r);
    const double halo = r + std::max(4.0, 2.0 * r);
    const Box box = clip_box(band, cx, cy, halo + ring_w);
    if (box.empty()) return;
    const double ring_c = r + 0.5 * ring_w;
    const float inv_half_w = static_cast<float>(2.0 / ring_w);
    const float inv_halo = static_cast<float>(1.0 / (halo - r));
    for (int y = box.y0; y < box.y1; ++y) {
        const double dy = (y + 0.5) - cy;
        for (int x = box.x0; x < box.x1; ++x) {
            const double dx = (x + 0.5) - cx;
            const double d = std::sqrt(dx * dx + dy * dy);
            float* p = band.at(x, y);
            // The dark disc (anti-aliased) hides what is behind it.
            const double cov_d = r + 0.5 - d;
            if (cov_d > 0.0) {
                const float keep = 1.0f - static_cast<float>(std::min(cov_d, 1.0));
                p[0] *= keep;
                p[1] *= keep;
                p[2] *= keep;
            }
            // Faint halo outside the horizon, brighter ring just outside it.
            float add_r = 0.0f, add_g = 0.0f, add_b = 0.0f;
            if (d > r && d < halo) {
                const float u = 1.0f - static_cast<float>(d - r) * inv_halo;
                const float k = kHaloStrength * u * u;
                add_r += kHaloColor[0] * k;
                add_g += kHaloColor[1] * k;
                add_b += kHaloColor[2] * k;
            }
            const float t = std::fabs(static_cast<float>(d - ring_c)) * inv_half_w;
            if (t < 1.0f) {
                const float k = kRingStrength * (1.0f - t);
                add_r += kRingColor[0] * k;
                add_g += kRingColor[1] * k;
                add_b += kRingColor[2] * k;
            }
            p[0] += add_r;
            p[1] += add_g;
            p[2] += add_b;
        }
    }
}

void draw_segment(const Band& band, double x0, double y0, double x1, double y1, double alpha, Rgb c) {
    if (!finite(x0) || !finite(y0) || !finite(x1) || !finite(y1)) return;
    constexpr double kReach = 1.5;  // pixels from the line that can be touched
    const double ex = x1 - x0;
    const double ey = y1 - y0;
    const double len2 = ex * ex + ey * ey;
    const double ymin = std::min(y0, y1) - kReach;
    const double ymax = std::max(y0, y1) + kReach;
    const int ya = std::max(band.y0, static_cast<int>(std::floor(ymin)));
    const int yb = std::min(band.y1, static_cast<int>(std::ceil(ymax)) + 1);
    const float a = static_cast<float>(alpha);
    for (int y = ya; y < yb; ++y) {
        const double yc = y + 0.5;
        // x range of the segment within reach of this row.
        double xlo = std::min(x0, x1);
        double xhi = std::max(x0, x1);
        if (std::fabs(ey) > 1e-12) {
            const double ta = (yc - kReach - y0) / ey;
            const double tb = (yc + kReach - y0) / ey;
            const double t0 = std::clamp(std::min(ta, tb), 0.0, 1.0);
            const double t1 = std::clamp(std::max(ta, tb), 0.0, 1.0);
            const double xa = x0 + t0 * ex;
            const double xb = x0 + t1 * ex;
            xlo = std::min(xa, xb);
            xhi = std::max(xa, xb);
        }
        const int xa = std::max(0, static_cast<int>(std::floor(xlo - kReach)));
        const int xb = std::min(band.width, static_cast<int>(std::ceil(xhi + kReach)) + 1);
        for (int x = xa; x < xb; ++x) {
            const double px = (x + 0.5) - x0;
            const double py = yc - y0;
            double t = len2 > 0.0 ? (px * ex + py * ey) / len2 : 0.0;
            t = std::clamp(t, 0.0, 1.0);
            const double dx = px - t * ex;
            const double dy = py - t * ey;
            const double cov_d = 1.0 - std::sqrt(dx * dx + dy * dy);  // a line one pixel wide
            if (cov_d <= 0.0) continue;
            const float w = a * static_cast<float>(std::min(cov_d, 1.0));
            float* p = band.at(x, y);
            p[0] = p[0] * (1.0f - w) + c.r * w;
            p[1] = p[1] * (1.0f - w) + c.g * w;
            p[2] = p[2] * (1.0f - w) + c.b * w;
        }
    }
}

void add_point(const Band& band, double cx, double cy, Rgb c) {
    const double fx = std::floor(cx);
    const double fy = std::floor(cy);
    if (fx < 0.0 || fx >= band.width || fy < band.y0 || fy >= band.y1) return;
    float* p = band.at(static_cast<int>(fx), static_cast<int>(fy));
    p[0] += c.r;
    p[1] += c.g;
    p[2] += c.b;
}

std::uint8_t to_byte(float v) {
    const float c = std::min(1.0f, std::max(0.0f, v));
    return static_cast<std::uint8_t>(c * 255.0f + 0.5f);
}

}  // namespace

void SoftRenderer::render(const Scene& scene, Image& image, int threads) {
    const int w = scene.width;
    const int h = scene.height;
    image.resize(w, h);
    accum_.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    if (w <= 0 || h <= 0) return;

    constexpr auto kHole = static_cast<std::uint8_t>(BodyKind::BlackHole);
    const int nt = std::max(1, std::min(effective_threads(threads, static_cast<std::size_t>(h) * 64), h));
    for_each_logical_thread(nt, [&](int t) {
        Band band{accum_.data(), w, static_cast<int>(static_cast<long long>(h) * t / nt),
                  static_cast<int>(static_cast<long long>(h) * (t + 1) / nt)};
        for (int y = band.y0; y < band.y1; ++y) {
            for (int x = 0; x < w; ++x) {
                float* p = band.at(x, y);
                p[0] = kBackground[0];
                p[1] = kBackground[1];
                p[2] = kBackground[2];
            }
        }
        for (std::size_t k = 0; k < scene.size(); ++k) {
            if (scene.kind[k] == kHole || !finite(scene.x[k]) || !finite(scene.y[k])) continue;
            if (scene.points) {
                add_point(band, scene.x[k], scene.y[k], unpack(scene.color[k]));
            } else {
                add_glow(band, scene.x[k], scene.y[k], scene.radius_px[k], unpack(scene.color[k]));
            }
        }
        for (std::size_t k = 0; k < scene.seg_alpha.size(); ++k) {
            draw_segment(band, scene.seg_x0[k], scene.seg_y0[k], scene.seg_x1[k], scene.seg_y1[k],
                         scene.seg_alpha[k], unpack(scene.seg_color[k]));
        }
        for (std::size_t k = 0; k < scene.size(); ++k) {
            if (!finite(scene.x[k]) || !finite(scene.y[k])) continue;
            if (scene.kind[k] == kHole) {
                draw_black_hole(band, scene.x[k], scene.y[k], scene.radius_px[k]);
            } else if (!scene.points) {
                draw_disc(band, scene.x[k], scene.y[k], scene.radius_px[k], unpack(scene.color[k]));
            }
        }
        for (int y = band.y0; y < band.y1; ++y) {
            for (int x = 0; x < w; ++x) {
                const float* p = band.at(x, y);
                std::uint8_t* q = image.pixel(x, y);
                q[0] = to_byte(p[0]);
                q[1] = to_byte(p[1]);
                q[2] = to_byte(p[2]);
                q[3] = 255;
            }
        }
    });
}

}  // namespace eh::view
