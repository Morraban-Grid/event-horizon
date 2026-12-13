#pragma once

#include <cstddef>
#include <vector>

#include "core/bodies.hpp"

namespace eh {

/// Gravitational acceleration of every body, stored as a Structure of Arrays.
struct Accelerations {
    std::vector<double> ax, ay, az;

    std::size_t size() const { return ax.size(); }

    /// Resizes all components and sets them to zero.
    void reset(std::size_t n) {
        ax.assign(n, 0.0);
        ay.assign(n, 0.0);
        az.assign(n, 0.0);
    }

    Vec3 operator[](std::size_t i) const { return {ax[i], ay[i], az[i]}; }
};

/// Parameters of the Newtonian gravity model.
struct GravityParams {
    /// Gravitational constant. Natural units (see ADR 0003) use G = 1.
    double G = 1.0;
    /// Plummer softening length, must be >= 0.
    double softening = 0.0;
    /// Execution policy: number of threads for the force loop. 0 means the
    /// OpenMP default; ignored when built without OpenMP. Does not change
    /// the result (see compute_accelerations).
    int threads = 0;
};

/// Computes the Newtonian acceleration of every body with a direct O(N^2)
/// pairwise sum (serial reference implementation):
///
///   a_i = G * sum_{j != i} m_j (r_j - r_i) / (|r_j - r_i|^2 + eps^2)^(3/2)
///
/// Two distinct bodies at exactly the same position with eps = 0 have an
/// undefined force; that pair is skipped instead of producing NaN.
///
/// The outer loop is parallelized with OpenMP. Every a_i is computed by a
/// single thread with a fixed summation order and there are no reductions, so
/// the result is bitwise identical for any thread count.
///
/// `out` is resized to match `bodies`. Throws ValidationError when G is not
/// finite and positive, the softening is negative or not finite, or the thread
/// count is negative.
void compute_accelerations(const Bodies& bodies, const GravityParams& params,
                           Accelerations& out);

/// Computes accelerations and jerks (da/dt along straight-line motion of every
/// body at its current velocity) with the direct O(N^2) sum, in one pass:
///
///   j_i = G * sum_j m_j [ v_ij / rho^3 - 3 (r_ij . v_ij) r_ij / rho^5 ],
///   rho^2 = |r_ij|^2 + eps^2
///
/// The accelerations are bitwise identical to compute_accelerations. As there,
/// each entry is computed by one thread in a fixed order, so both outputs are
/// bitwise identical for any thread count. Coincident pairs with eps = 0 are
/// skipped. Throws ValidationError for invalid parameters.
void compute_acceleration_and_jerk(const Bodies& bodies, const GravityParams& params,
                                   Accelerations& acc, Accelerations& jerk);

}  // namespace eh
