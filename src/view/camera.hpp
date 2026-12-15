#pragma once

#include <cstdint>

#include "core/bodies.hpp"
#include "core/vec3.hpp"

namespace eh::view {

/// Orbit camera (spec 004 R4). World z is up. The eye sits at
/// `target + distance * (cos p cos y, cos p sin y, sin p)` and looks at the target.
struct Camera {
    Vec3 target;
    double yaw = 0.6;       ///< radians
    double pitch = 0.4;     ///< radians, kept inside (-pi/2, pi/2)
    double distance = 10.0; ///< eye to target, > 0
    double fov_y = 1.0;     ///< vertical field of view in radians, in (0, pi)
    bool orthographic = false;  ///< same visible height at the target as the perspective view

    Vec3 eye() const;
    /// Orthonormal basis: `forward` looks at the target, `right` and `up` span the image.
    void basis(Vec3& forward, Vec3& right, Vec3& up) const;

    /// Orbit by angle deltas (pitch is clamped), zoom by a factor (distance *= factor,
    /// clamped to [1e-12, 1e12]) and pan in the image plane in world units.
    void orbit(double d_yaw, double d_pitch);
    void zoom(double factor);
    void pan(double right_units, double up_units);
};

/// A point in image coordinates (pixels, y down) and its distance along the view axis.
struct Projected {
    double x = 0.0;
    double y = 0.0;
    double depth = 0.0;
    double scale = 0.0;   ///< pixels per world unit at that point
    bool in_front = false;///< depth beyond the near plane
};

/// Nearest visible depth, as a fraction of the camera distance.
inline constexpr double kNearFraction = 1e-3;

/// A camera prepared for projecting many points: the basis and the focal length are
/// computed once. Build it with make_view().
struct ProjectionView {
    Vec3 eye, forward, right, up;
    double focal = 0.0;       ///< pixels at distance 1 (perspective) or per distance unit
    double ortho_scale = 0.0; ///< pixels per world unit, orthographic only
    double near_depth = 0.0;
    double half_w = 0.0;
    double half_h = 0.0;
    bool orthographic = false;
};
ProjectionView make_view(const Camera& camera, int width, int height);
Projected project(const ProjectionView& view, const Vec3& p);

/// Projects a world point into an image of `width x height` pixels (perspective or
/// orthographic as the camera says). The image centre is the camera target.
Projected project(const Camera& camera, const Vec3& p, int width, int height);

/// What the camera follows (spec 004 R4).
enum class TargetMode { Origin, CenterOfMass, MostMassive, BodyId };

/// Resolves a follow target to a position. `BodyId` falls back to the centre of mass
/// if the body no longer exists; `fell_back` (if given) tells whether that happened.
/// With zero total mass the centre of mass is the plain mean position.
Vec3 resolve_target(const Bodies& bodies, TargetMode mode, std::uint32_t id = 0,
                    bool* fell_back = nullptr);

/// A camera that frames the bodies within the 95th percentile of the distance from the
/// centre of mass (spec 004 R5), keeping the angles and projection of `base`.
Camera auto_frame(const Bodies& bodies, double aspect, Camera base = {});

}  // namespace eh::view
