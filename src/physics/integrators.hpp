#pragma once

#include <concepts>

#include "core/bodies.hpp"
#include "physics/gravity.hpp"

namespace eh {

/// A time integrator advances `bodies` by one fixed step `dt`.
///
/// Contract: on entry `acc` holds the accelerations of `bodies` at the current
/// positions (call compute_accelerations once before the first step). On exit
/// it holds the accelerations at the new positions, so each step costs exactly
/// one force evaluation.
template <class I>
concept Integrator = requires(I integrator, Bodies& bodies, Accelerations& acc,
                              const GravityParams& params, double dt) {
    integrator.step(bodies, acc, params, dt);
};

/// Leapfrog in kick-drift-kick form. Second order and symplectic.
class Leapfrog {
public:
    void step(Bodies& bodies, Accelerations& acc, const GravityParams& params, double dt);
};

/// Velocity Verlet. Second order and symplectic. With a fixed step it is
/// mathematically equivalent to Leapfrog, but it is organized as
/// position update first, then velocity update with the averaged acceleration.
class VelocityVerlet {
public:
    void step(Bodies& bodies, Accelerations& acc, const GravityParams& params, double dt);

private:
    Accelerations previous_;  // reused buffer, avoids per-step allocation
};

static_assert(Integrator<Leapfrog>);
static_assert(Integrator<VelocityVerlet>);

}  // namespace eh
