#include "view/camera.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace eh::view {

namespace {
constexpr double kMaxPitch = std::numbers::pi / 2.0 - 1e-3;
}

Vec3 Camera::eye() const {
    const double cp = std::cos(pitch);
    return target + distance * Vec3{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
}

void Camera::basis(Vec3& forward, Vec3& right, Vec3& up) const {
    const double cp = std::cos(pitch);
    forward = -Vec3{cp * std::cos(yaw), cp * std::sin(yaw), std::sin(pitch)};
    right = cross(forward, Vec3{0, 0, 1});
    right /= norm(right);  // pitch is clamped away from +-pi/2, so this is never zero
    up = cross(right, forward);
}

void Camera::orbit(double d_yaw, double d_pitch) {
    yaw += d_yaw;
    pitch = std::clamp(pitch + d_pitch, -kMaxPitch, kMaxPitch);
}

void Camera::zoom(double factor) { distance = std::clamp(distance * factor, 1e-12, 1e12); }

void Camera::pan(double right_units, double up_units) {
    Vec3 f, r, u;
    basis(f, r, u);
    target += right_units * r + up_units * u;
}

ProjectionView make_view(const Camera& camera, int width, int height) {
    ProjectionView v;
    camera.basis(v.forward, v.right, v.up);
    v.eye = camera.eye();
    v.half_w = 0.5 * static_cast<double>(width);
    v.half_h = 0.5 * static_cast<double>(height);
    v.focal = v.half_h / std::tan(0.5 * camera.fov_y);
    v.orthographic = camera.orthographic;
    v.ortho_scale = v.focal / camera.distance;
    v.near_depth = kNearFraction * camera.distance;
    return v;
}

Projected project(const ProjectionView& v, const Vec3& p) {
    const Vec3 d = p - v.eye;
    Projected out;
    out.depth = dot(d, v.forward);
    out.in_front = out.depth > v.near_depth;
    // Behind the camera the perspective division flips sign; callers check in_front.
    out.scale = v.orthographic ? v.ortho_scale : (out.depth != 0.0 ? v.focal / out.depth : 0.0);
    out.x = v.half_w + out.scale * dot(d, v.right);
    out.y = v.half_h - out.scale * dot(d, v.up);
    return out;
}

Projected project(const Camera& camera, const Vec3& p, int width, int height) {
    return project(make_view(camera, width, height), p);
}

Vec3 resolve_target(const Bodies& bodies, TargetMode mode, std::uint32_t id, bool* fell_back) {
    if (fell_back) *fell_back = false;
    const std::size_t n = bodies.size();
    if (n == 0) return {};
    auto center_of_mass = [&] {
        Vec3 sum;
        double m = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            sum += bodies.mass(i) * bodies.position(i);
            m += bodies.mass(i);
        }
        if (m > 0.0) return sum / m;
        Vec3 mean;
        for (std::size_t i = 0; i < n; ++i) mean += bodies.position(i);
        return mean / static_cast<double>(n);
    };
    switch (mode) {
        case TargetMode::Origin:
            return {};
        case TargetMode::CenterOfMass:
            return center_of_mass();
        case TargetMode::MostMassive: {
            std::size_t best = 0;  // ties go to the smaller id
            for (std::size_t i = 1; i < n; ++i) {
                if (bodies.mass(i) > bodies.mass(best) ||
                    (bodies.mass(i) == bodies.mass(best) && bodies.id(i) < bodies.id(best))) {
                    best = i;
                }
            }
            return bodies.position(best);
        }
        case TargetMode::BodyId:
            for (std::size_t i = 0; i < n; ++i) {
                if (bodies.id(i) == id) return bodies.position(i);
            }
            if (fell_back) *fell_back = true;
            return center_of_mass();
    }
    return {};
}

Camera auto_frame(const Bodies& bodies, double aspect, Camera base) {
    base.target = resolve_target(bodies, TargetMode::CenterOfMass);
    std::vector<double> dist;
    dist.reserve(bodies.size());
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        dist.push_back(norm(bodies.position(i) - base.target));
    }
    double radius = 0.0;
    if (!dist.empty()) {
        // 95th percentile: the smallest radius holding at least 95% of the bodies.
        const std::size_t k = static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(dist.size()))) - 1;
        std::nth_element(dist.begin(), dist.begin() + static_cast<std::ptrdiff_t>(k), dist.end());
        radius = dist[k];
    }
    if (!(radius > 0.0)) radius = 1.0;
    // A sphere of that radius fits the narrower of the two half angles of view.
    const double half_v = 0.5 * base.fov_y;
    const double half_h = std::atan(std::tan(half_v) * std::max(aspect, 1e-6));
    base.distance = radius / std::sin(std::min(half_v, half_h));
    return base;
}

}  // namespace eh::view
