#pragma once

#include <vector>

#include "core/bodies.hpp"
#include "physics/force_model.hpp"
#include "physics/gravity.hpp"

namespace eh {

/// First post-Newtonian (1PN) gravity of N bodies: the Einstein-Infeld-Hoffmann (EIH)
/// equations of motion in harmonic coordinates (spec 003 R2).
///
/// The acceleration of body i is the Newtonian one plus a correction of relative order
/// 1/c^2 that depends on the positions, the velocities and the Newtonian accelerations
/// of all bodies:
///
///   a_i = a_N,i + A_i / c^2
///
///   A_i = sum_{j != i} { -(G m_j / r_ij^2) n_ij [ -4 Phi_i - Phi_j + v_i^2 + 2 v_j^2
///                          - 4 v_i.v_j - 3/2 (n_ij.v_j)^2 - 1/2 r_ij.a_j ]
///                        + (G m_j / r_ij^2) [ n_ij.(4 v_i - 3 v_j) ] (v_i - v_j)
///                        + 7/2 G m_j a_j / r_ij }
///
/// with r_ij = r_i - r_j, n_ij = r_ij / |r_ij|, Phi_k = sum_{l != k} G m_l / r_kl and
/// a_j the Newtonian acceleration of body j. Substituting the Newtonian accelerations
/// is consistent to 1PN; the result differs from the full Euler-Lagrange solution only
/// at order 1/c^4. tools/derive_1pn.py derives this form from the EIH Lagrangian and
/// checks it against Blanchet's closed two-body formula (agreement 2e-15).
///
/// Softening: every separation r is replaced by sqrt(r^2 + eps^2), both in the Newtonian
/// part and in the corrections, so the result stays finite; with eps = 0 it is exact.
/// Coincident bodies without softening contribute nothing, as in the Newtonian kernel.
///
/// Thread safety: the object keeps scratch buffers, so call compute() from one thread
/// at a time per object (it is internally parallel). After the first call with a given
/// number of bodies, compute() does not allocate. The result is bitwise identical for
/// any thread count: one thread computes the whole sum of each body in a fixed order.
class PostNewtonianForce {
public:
    /// `c` is the speed of light in the units of the simulation (G = params.G).
    /// Throws ValidationError if c is not finite and positive.
    PostNewtonianForce(const GravityParams& params, double c);

    /// Throws ValidationError for invalid gravity parameters.
    void compute(const Bodies& bodies, Accelerations& out) const;

    double speed_of_light() const { return c_; }
    const GravityParams& params() const { return params_; }

private:
    GravityParams params_;
    double c_;
    // Scratch, reused between calls.
    mutable Accelerations newtonian_;
    mutable std::vector<double> phi_;
};

/// Schwarzschild radius `r_s = 2 G M / c^2` (spec 003 R8, A9).
///
/// Computed with error-free products (fma) and one correction step, so the result is
/// within 1 ulp of the exact value (in practice correctly rounded) instead of the
/// up to 1.5 ulp of the naive `2 G M / (c c)`. Throws ValidationError unless G, M and c
/// are finite and positive.
double horizon_radius(double G, double mass, double c);

/// The conserved 1PN quantities are E = E_0 + E_1 / c^2 and P = P_0 + P_1 / c^2, where
/// E_0 and P_0 are the Newtonian energy and momentum. This holds the 1/c^2 terms,
/// derived from the EIH Lagrangian (tools/derive_1pn.py):
///
///   E_1 = sum_a 3/8 m_a v_a^4
///       + sum_{a<b} (G m_a m_b / r_ab) [ 3/2 (v_a^2 + v_b^2) - 7/2 v_a.v_b
///                                        - 1/2 (n.v_a)(n.v_b) ]
///       + 1/2 sum_a m_a Phi_a^2
///   P_1 = sum_a 1/2 m_a v_a^2 v_a
///       - 1/2 sum_{a<b} (G m_a m_b / r_ab) [ (v_a + v_b) + (n.(v_a + v_b)) n ]
struct PostNewtonianTerms {
    double energy = 0.0;
    Vec3 momentum;
};

/// O(N^2), serial, deterministic. Uses the same softened separations as the force.
PostNewtonianTerms compute_post_newtonian_terms(const Bodies& bodies, const GravityParams& params);

/// compute_diagnostics plus the conserved 1PN energy and momentum:
/// `pn_energy = total_energy + E_1 / c^2`, `pn_momentum = momentum + P_1 / c^2`, and
/// `post_newtonian = true`. Same cost as compute_diagnostics plus an O(N^2) pass.
struct Diagnostics;
Diagnostics compute_post_newtonian_diagnostics(const Bodies& bodies, const GravityParams& params,
                                               double c);

}  // namespace eh
