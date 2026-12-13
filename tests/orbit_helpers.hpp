#pragma once

#include <cmath>
#include <numbers>

#include "core/bodies.hpp"

namespace eh::testing {

/// Two bodies on a circular orbit around their common centre of mass, in
/// natural units (G = 1). The centre of mass is at rest at the origin and the
/// orbit lies in the xy plane, counter-clockwise.
struct TwoBodyCircular {
    Bodies bodies;
    double period = 0.0;  ///< Orbital period from Kepler's third law.

    TwoBodyCircular(double m1, double m2, double separation) {
        const double total = m1 + m2;
        const double v_rel = std::sqrt(total / separation);
        bodies.add(m1, {-m2 / total * separation, 0, 0}, {0, -m2 / total * v_rel, 0});
        bodies.add(m2, {m1 / total * separation, 0, 0}, {0, m1 / total * v_rel, 0});
        period = 2.0 * std::numbers::pi * std::sqrt(separation * separation * separation / total);
    }
};

/// Two bodies on a Kepler ellipse around their common centre of mass, in natural
/// units (G = 1), starting at pericentre. The centre of mass is at rest at the
/// origin and the orbit lies in the xy plane, counter-clockwise.
struct TwoBodyEccentric {
    Bodies bodies;
    double period = 0.0;  ///< Orbital period from Kepler's third law.

    /// `a` is the semi-major axis of the relative orbit and `e` its eccentricity.
    TwoBodyEccentric(double m1, double m2, double a, double e) {
        const double total = m1 + m2;
        const double rp = a * (1.0 - e);
        const double vp = std::sqrt(total * (1.0 + e) / rp);
        bodies.add(m1, {-m2 / total * rp, 0, 0}, {0, -m2 / total * vp, 0});
        bodies.add(m2, {m1 / total * rp, 0, 0}, {0, m1 / total * vp, 0});
        period = 2.0 * std::numbers::pi * std::sqrt(a * a * a / total);
    }
};

}  // namespace eh::testing
