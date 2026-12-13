#include "physics/integrators.hpp"

#include <cmath>
#include <utility>

#include "core/error.hpp"

namespace eh {

namespace {

void check_step(const Bodies& bodies, const Accelerations& acc, double dt) {
    if (!std::isfinite(dt) || dt <= 0.0) {
        throw ValidationError("time step dt must be finite and positive");
    }
    if (acc.size() != bodies.size()) {
        throw ValidationError("accelerations are not primed: call compute_accelerations first");
    }
}

}  // namespace

void Leapfrog::step(Bodies& bodies, Accelerations& acc, const GravityParams& params, double dt) {
    check_step(bodies, acc, dt);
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

    compute_accelerations(bodies, params, acc);

    // Kick (half) with the new accelerations.
    for (std::size_t i = 0; i < n; ++i) {
        bodies.vx()[i] += half * acc.ax[i];
        bodies.vy()[i] += half * acc.ay[i];
        bodies.vz()[i] += half * acc.az[i];
    }
}

void VelocityVerlet::step(Bodies& bodies, Accelerations& acc, const GravityParams& params,
                          double dt) {
    check_step(bodies, acc, dt);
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
    compute_accelerations(bodies, params, acc);

    // v(t+dt) = v + (a_old + a_new) dt / 2
    const double half = 0.5 * dt;
    for (std::size_t i = 0; i < n; ++i) {
        bodies.vx()[i] += half * (previous_.ax[i] + acc.ax[i]);
        bodies.vy()[i] += half * (previous_.ay[i] + acc.ay[i]);
        bodies.vz()[i] += half * (previous_.az[i] + acc.az[i]);
    }
}

}  // namespace eh
