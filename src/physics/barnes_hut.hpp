#pragma once

#include "core/bodies.hpp"
#include "physics/force_model.hpp"
#include "physics/gravity.hpp"
#include "spatial/octree.hpp"

namespace eh {

/// Barnes-Hut tree gravity, O(N log N) (spec 002 R3, R4).
///
/// A tree node of side `s` at distance `d` from a body acts as a single point
/// mass at its centre of mass when `s / d < theta` (monopole approximation).
/// A node that contains the body being evaluated is never approximated, so a
/// body never attracts itself. The softening is the same Plummer softening as
/// DirectForce. With `theta = 0` every node is opened and the result equals the
/// direct sum up to round-off.
///
/// Parallelism: bodies are evaluated in parallel, each acceleration written by
/// one thread, and the tree depends only on the positions, so the result is
/// bitwise identical for any thread count.
///
/// The tree buffers are reused between calls, so `compute` is not reentrant:
/// do not call it concurrently on the same object.
///
/// Barnes-Hut forces are not pairwise antisymmetric, so linear momentum is
/// conserved only approximately (spec 002 A6).
class BarnesHutForce {
public:
    /// `theta` must be in [0, 2]. Scenario files restrict it to (0, 2]; zero is
    /// allowed here so tests can compare against the direct sum.
    BarnesHutForce(const GravityParams& gravity, double theta);

    /// Throws ValidationError if the parameters are invalid.
    void compute(const Bodies& bodies, Accelerations& out) const;

    const GravityParams& params() const { return gravity_; }
    double theta() const { return theta_; }

    /// The tree built by the last call to compute (for inspection and tests).
    const Octree& tree() const { return tree_; }

private:
    GravityParams gravity_;
    double theta_;
    mutable Octree tree_;
};

static_assert(ForceModel<BarnesHutForce>);

}  // namespace eh
