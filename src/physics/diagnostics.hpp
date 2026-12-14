#pragma once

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
};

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
