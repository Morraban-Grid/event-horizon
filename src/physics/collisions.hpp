#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/bodies.hpp"
#include "physics/gravity.hpp"
#include "spatial/octree.hpp"

namespace eh {

/// How collisions are detected (spec 002 R12).
enum class CollisionMethod {
    Direct,  ///< All pairs, O(N^2). Pairs with the direct force model.
    Tree,    ///< Octree range queries, about O(N log N). Pairs with Barnes-Hut.
};

/// Two overlapping bodies, as indices into the bodies at the time of detection.
/// Always `id(a) < id(b)`.
struct CollisionPair {
    std::uint32_t a;
    std::uint32_t b;
};

/// Finds every pair of overlapping bodies: `|r_i - r_j| < radius_i + radius_j`.
///
/// A body with radius 0 takes part in no collision, not even with a larger body.
/// The result is sorted by `(id_a, id_b)`, so it is identical for any thread
/// count and for both methods. Buffers are reused between calls.
class CollisionDetector {
public:
    /// Detects collisions with `threads` logical threads (0 = OpenMP default).
    /// The returned reference stays valid until the next call. Throws
    /// ValidationError for a negative thread count.
    const std::vector<CollisionPair>& detect(const Bodies& bodies, CollisionMethod method,
                                             int threads = 0);

private:
    void detect_direct(const Bodies& bodies, int nt);
    void detect_tree(const Bodies& bodies, int nt);
    void gather(const Bodies& bodies, int nt);

    /// Tight box around the collidable bodies of a tree node, and their largest radius.
    struct Extent {
        double lo[3];
        double hi[3];
        double max_radius;
    };

    Octree tree_;
    std::vector<Extent> extents_;
    std::vector<std::vector<CollisionPair>> buffers_;  // one per logical thread
    std::vector<CollisionPair> pairs_;
};

/// What one call to CollisionSystem::resolve did.
struct MergeReport {
    std::size_t merges = 0;   ///< Bodies removed (each merge removes exactly one).
    double lost_energy = 0.0; ///< E_before - E_after summed over the merges of this call.
};

/// Detects collisions and merges the colliding bodies (spec 002 R13, R14, R16).
///
/// Pairs are processed serially in ascending order of `(id_a, id_b)`. In each
/// merge the more massive body survives (a tie goes to the smaller id) and keeps
/// its id; the merged body has the summed mass, the centre-of-mass position and
/// velocity (the plain mean if the total mass is zero) and the volume-conserving
/// radius `(r1^3 + r2^3)^(1/3)`. A pair whose bodies were already merged into
/// another body is redirected to that body and merged only if the merged bodies
/// still overlap. Overlaps created by a merge itself are found on the next call.
///
/// Black holes (spec 003 R9, R10; needs `speed_of_light`): in a merge that involves a
/// black hole, the black hole survives (the more massive one if both are, ties to the
/// smaller id), whatever the masses, and the result is a black hole whose radius is
/// `2 G M_total / c^2` (linear in mass). Two ordinary bodies merge as above. A body of
/// radius 0 never collides, also not with a black hole (a point particle is not
/// absorbed).
///
/// Merged bodies are removed from `bodies` with their order preserved. Afterwards
/// the caller must recompute accelerations and reset integrator caches.
///
/// Energy bookkeeping: every merge adds `E_before - E_after` of the whole system
/// to `lost_energy()` (it is positive when the merge dissipates kinetic energy, but
/// can be negative: replacing two bodies by one point removes their mutual
/// binding energy and moves mass relative to the others), computed exactly with the same softened potential as the
/// force model (an O(N) sum per merge). Adding `lost_energy()` to the current
/// total energy gives a quantity that merges do not change.
///
/// With a `speed_of_light` (a 1PN run) the energy is the 1PN one (spec 003 R12). It is
/// not a sum over pairs, so it is measured on the whole system before and after the
/// merges of a call: O(N^2), only in calls that merge, and serial so that the result
/// is bitwise identical for any thread count.
class CollisionSystem {
public:
    /// `speed_of_light` is required for black holes to merge; it is the `c` of the run.
    CollisionSystem(CollisionMethod method, const GravityParams& gravity,
                    std::optional<double> speed_of_light = std::nullopt);

    /// Detects and resolves collisions. Throws ValidationError for invalid gravity
    /// parameters.
    MergeReport resolve(Bodies& bodies);

    /// Sum of `E_before - E_after` over all merges so far (negative if merging
    /// raised the energy).
    double lost_energy() const { return lost_energy_; }
    /// Total number of merges so far.
    std::size_t total_merges() const { return total_merges_; }
    CollisionMethod method() const { return method_; }

private:
    std::uint32_t find_owner(std::uint32_t i);
    double merge(Bodies& bodies, std::uint32_t a, std::uint32_t b);
    double post_newtonian_energy(const Bodies& bodies) const;

    CollisionMethod method_;
    GravityParams gravity_;
    std::optional<double> c_;
    CollisionDetector detector_;
    std::vector<std::uint32_t> owner_;
    std::vector<std::uint8_t> consumed_;
    double lost_energy_ = 0.0;
    std::size_t total_merges_ = 0;
};

/// Largest time step that keeps every approaching pair of collidable bodies from
/// tunnelling through each other (spec 002 R15).
///
/// For a pair at distance `d` with radii `r1`, `r2`, gap `g = d - r1 - r2 > 0` and
/// closing speed `v_c = -(r . v) / d > 0`, a step may close at most
///
///   max(g / 4, (r1 + r2) / 10)
///
/// of the distance, so `dt <= max(g/4, (r1+r2)/10) / v_c`. The second term matters
/// because limiting only to a fraction of the gap would never let the bodies touch
/// (each step would close 1/4 of the remaining gap, forever). Pairs that are
/// separating, already overlapping, or that include a body of radius 0 impose no
/// limit. Accelerations are ignored (first-order estimate). Returns +infinity when
/// nothing constrains the step. The result does not depend on the thread count.
double collision_step_limit(const Bodies& bodies, int threads = 0);

}  // namespace eh
