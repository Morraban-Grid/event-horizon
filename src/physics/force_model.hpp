#pragma once

#include <concepts>

#include "core/bodies.hpp"
#include "physics/gravity.hpp"

namespace eh {

/// Jerk (time derivative of the acceleration) of every body. It has the same
/// shape as the accelerations, so it reuses that type.
using Jerks = Accelerations;

/// A force model computes the acceleration of every body from the current
/// positions (and masses). Integrators are written against this concept, so a
/// model is chosen at compile time with no virtual calls in the hot path.
///
/// Requirements: `compute` is const, resizes `out` to match `bodies`, writes
/// every component of every entry and must not depend on previous contents.
template <class F>
concept ForceModel = requires(const F& force, const Bodies& bodies, Accelerations& out) {
    force.compute(bodies, out);
};

/// A force model that can also compute jerks, as needed by Hermite integrators.
/// `compute(bodies, acc, jerk)` fills both in one pass.
template <class F>
concept JerkForceModel =
    ForceModel<F> && requires(const F& force, const Bodies& bodies, Accelerations& acc, Jerks& jerk) {
        force.compute(bodies, acc, jerk);
    };

/// Direct O(N^2) pairwise Newtonian gravity (see compute_accelerations).
class DirectForce {
public:
    explicit DirectForce(const GravityParams& params = {}) : params_(params) {}

    /// Throws ValidationError if the gravity parameters are invalid.
    void compute(const Bodies& bodies, Accelerations& out) const {
        compute_accelerations(bodies, params_, out);
    }

    /// Accelerations and jerks in one pass (see compute_acceleration_and_jerk).
    void compute(const Bodies& bodies, Accelerations& acc, Jerks& jerk) const {
        compute_acceleration_and_jerk(bodies, params_, acc, jerk);
    }

    const GravityParams& params() const { return params_; }

private:
    GravityParams params_;
};

static_assert(ForceModel<DirectForce>);
static_assert(JerkForceModel<DirectForce>);

}  // namespace eh
