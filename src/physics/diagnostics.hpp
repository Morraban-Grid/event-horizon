#pragma once

#include <limits>

#include "core/bodies.hpp"
#include "core/vec3.hpp"
#include "physics/gravity.hpp"

namespace eh {

/// Conserved quantities of the system at one instant.
struct Diagnostics {
    double kinetic_energy = 0.0;
    double potential_energy = 0.0;
    double total_energy = 0.0;
    Vec3 momentum;          ///< Total linear momentum, sum of m v.
    Vec3 angular_momentum;  ///< Total angular momentum about the origin, sum of m r x v.
    /// Post-Newtonian runs (spec 003 R12): the conserved 1PN energy and momentum, that is
    /// the Newtonian ones plus the 1/c^2 terms. Zero when `post_newtonian` is false.
    bool post_newtonian = false;
    double pn_energy = 0.0;
    Vec3 pn_momentum;
    /// Validity of 1PN (spec 003 R11), post-Newtonian runs only: the smallest distance
    /// between a black hole and any other body in units of the black hole's horizon
    /// radius (+infinity without a black hole or a partner), and the largest speed in
    /// units of c.
    double min_d_over_rs = std::numeric_limits<double>::infinity();
    double max_v_over_c = 0.0;
};

/// Thresholds below and above which 1PN is not trustworthy (spec 003 R11).
inline constexpr double kMinDistanceOverHorizon = 10.0;
inline constexpr double kMaxSpeedOverC = 0.3;

/// Computes energies and momenta. The potential energy uses the same Plummer
/// softening as the force, so it is consistent with compute_accelerations:
///
///   U = -G * sum_{i<j} m_i m_j / sqrt(|r_j - r_i|^2 + eps^2)
///
/// Coincident pairs with eps = 0 are skipped, as in the force kernel.
Diagnostics compute_diagnostics(const Bodies& bodies, const GravityParams& params);

/// |E - E0| / |E0|. Returns |E - E0| when E0 is zero.
double relative_energy_drift(double initial_energy, double current_energy);

}  // namespace eh
