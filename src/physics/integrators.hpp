#pragma once

#include <concepts>
#include <utility>

#include "core/bodies.hpp"
#include "physics/force_model.hpp"
#include "physics/gravity.hpp"

namespace eh {

namespace detail {
/// Throws ValidationError for a bad step or accelerations that were not primed.
void check_step(const Bodies& bodies, const Accelerations& acc, double dt);
}  // namespace detail

/// A time integrator advances `bodies` by one fixed step `dt` using a force
/// model.
///
/// Contract: on entry `acc` holds the accelerations of `bodies` at the current
/// positions (call `force.compute` once before the first step). On exit it holds
/// the accelerations at the new positions, so each step costs exactly one force
/// evaluation.
///
/// Every integrator also accepts `GravityParams` in place of a force model, as a
/// shorthand for `DirectForce(params)`.
template <class I>
concept Integrator = requires(I integrator, Bodies& bodies, Accelerations& acc,
                              const DirectForce& force, double dt) {
    integrator.step(bodies, acc, force, dt);
};

/// Leapfrog in kick-drift-kick form. Second order and symplectic.
class Leapfrog {
public:
    template <ForceModel F>
    void step(Bodies& bodies, Accelerations& acc, const F& force, double dt) {
        detail::check_step(bodies, acc, dt);
        const std::size_t n = bodies.size();
        const double half = 0.5 * dt;

        // Kick (half), drift (full).
        for (std::size_t i = 0; i < n; ++i) {
            bodies.vx()[i] += half * acc.ax[i];
            bodies.vy()[i] += half * acc.ay[i];
            bodies.vz()[i] += half * acc.az[i];
            bodies.px()[i] += dt * bodies.vx()[i];
            bodies.py()[i] += dt * bodies.vy()[i];
            bodies.pz()[i] += dt * bodies.vz()[i];
        }

        force.compute(bodies, acc);

        // Kick (half) with the new accelerations.
        for (std::size_t i = 0; i < n; ++i) {
            bodies.vx()[i] += half * acc.ax[i];
            bodies.vy()[i] += half * acc.ay[i];
            bodies.vz()[i] += half * acc.az[i];
        }
    }

    void step(Bodies& bodies, Accelerations& acc, const GravityParams& params, double dt) {
        step(bodies, acc, DirectForce(params), dt);
    }
};

/// Velocity Verlet. Second order and symplectic. With a fixed step it is
/// mathematically equivalent to Leapfrog, but it is organized as
/// position update first, then velocity update with the averaged acceleration.
class VelocityVerlet {
public:
    template <ForceModel F>
    void step(Bodies& bodies, Accelerations& acc, const F& force, double dt) {
        detail::check_step(bodies, acc, dt);
        const std::size_t n = bodies.size();
        const double half_dt2 = 0.5 * dt * dt;

        // x(t+dt) = x + v dt + a dt^2 / 2
        for (std::size_t i = 0; i < n; ++i) {
            bodies.px()[i] += dt * bodies.vx()[i] + half_dt2 * acc.ax[i];
            bodies.py()[i] += dt * bodies.vy()[i] + half_dt2 * acc.ay[i];
            bodies.pz()[i] += dt * bodies.vz()[i] + half_dt2 * acc.az[i];
        }

        // Keep the old accelerations: swap, then evaluate the new ones into `acc`.
        std::swap(acc, previous_);
        force.compute(bodies, acc);

        // v(t+dt) = v + (a_old + a_new) dt / 2
        const double half = 0.5 * dt;
        for (std::size_t i = 0; i < n; ++i) {
            bodies.vx()[i] += half * (previous_.ax[i] + acc.ax[i]);
            bodies.vy()[i] += half * (previous_.ay[i] + acc.ay[i]);
            bodies.vz()[i] += half * (previous_.az[i] + acc.az[i]);
        }
    }

    void step(Bodies& bodies, Accelerations& acc, const GravityParams& params, double dt) {
        step(bodies, acc, DirectForce(params), dt);
    }

private:
    Accelerations previous_;  // reused buffer, avoids per-step allocation
};

static_assert(Integrator<Leapfrog>);
static_assert(Integrator<VelocityVerlet>);

}  // namespace eh
