#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "physics/force_model.hpp"

namespace eh {

/// Second-order symmetric integrator for forces that depend on the velocities, such as
/// the 1PN force (spec 003 R6).
///
/// One step of length dt is the composition drift(dt/2), kick(dt), drift(dt/2) where
/// the kick is the implicit midpoint rule in the velocity:
///
///   x_h = x + (dt/2) v
///   v'  = v + dt a(x_h, (v + v')/2)        solved by fixed-point iteration from v' = v
///   x'  = x_h + (dt/2) v'
///
/// The kick is time-symmetric (reversing dt undoes it), hence so is the step, which
/// gives second order and the good long-term energy behaviour of Verlet methods. For a
/// force that does not depend on the velocity the first iteration is already exact and
/// the scheme is the drift-kick-drift Verlet method.
///
/// The iteration contracts by a factor of order dt * |da/dv|, which is about
/// dt * G m / (c^2 r^2) for the 1PN force, so it converges in 2 to 4 sweeps unless dt is
/// far too large for the encounter. If it does not reach `tolerance` within
/// `max_iterations`, step() restores the state it was given and throws Error: it never
/// continues with an unconverged step.
///
/// Cost: one force evaluation per iteration (typically 3 per step). No allocation after
/// the first step with a given number of bodies.
class PnVerlet {
public:
    /// `tolerance` is relative to the largest speed: the iteration stops when the
    /// largest velocity change of a sweep is at most tolerance * max |v|. Throws
    /// ValidationError for max_iterations < 2 or a tolerance that is not positive.
    explicit PnVerlet(int max_iterations = 20, double tolerance = 1e-14)
        : max_iterations_(max_iterations), tolerance_(tolerance) {
        if (max_iterations < 2) throw ValidationError("pn_verlet needs at least 2 iterations");
        if (!std::isfinite(tolerance) || tolerance <= 0.0) {
            throw ValidationError("pn_verlet tolerance must be finite and positive");
        }
    }

    /// Advances the bodies by dt > 0. Throws ValidationError for a bad dt and Error when
    /// the implicit velocity update does not converge (the bodies are then unchanged).
    template <ForceModel F>
    void step(Bodies& bodies, const F& force, double dt) {
        if (!std::isfinite(dt) || dt <= 0.0) {
            throw ValidationError("time step dt must be finite and positive");
        }
        const std::size_t n = bodies.size();
        if (n == 0) return;
        save(bodies);

        const double half = 0.5 * dt;
        for (std::size_t i = 0; i < n; ++i) {
            bodies.px()[i] += half * v0x_[i];
            bodies.py()[i] += half * v0y_[i];
            bodies.pz()[i] += half * v0z_[i];
        }

        // Fixed-point iteration for the new velocity, starting from the old one.
        vnx_ = v0x_;
        vny_ = v0y_;
        vnz_ = v0z_;
        bool converged = false;
        iterations_ = 0;
        for (int k = 0; k < max_iterations_ && !converged; ++k) {
            for (std::size_t i = 0; i < n; ++i) {  // the force reads the velocity in `bodies`
                bodies.vx()[i] = 0.5 * (v0x_[i] + vnx_[i]);
                bodies.vy()[i] = 0.5 * (v0y_[i] + vny_[i]);
                bodies.vz()[i] = 0.5 * (v0z_[i] + vnz_[i]);
            }
            force.compute(bodies, acc_);
            ++iterations_;

            double change = 0.0;
            double scale = 0.0;
            for (std::size_t i = 0; i < n; ++i) {
                const double nx = v0x_[i] + dt * acc_.ax[i];
                const double ny = v0y_[i] + dt * acc_.ay[i];
                const double nz = v0z_[i] + dt * acc_.az[i];
                change = std::max({change, std::abs(nx - vnx_[i]), std::abs(ny - vny_[i]),
                                   std::abs(nz - vnz_[i])});
                scale = std::max({scale, std::abs(nx), std::abs(ny), std::abs(nz)});
                vnx_[i] = nx;
                vny_[i] = ny;
                vnz_[i] = nz;
            }
            if (!std::isfinite(change) || !std::isfinite(scale)) break;  // diverged
            converged = change <= tolerance_ * scale;
        }
        total_iterations_ += static_cast<std::size_t>(iterations_);

        if (!converged) {
            restore(bodies);
            throw Error("pn_verlet: the implicit velocity update did not converge in " +
                        std::to_string(max_iterations_) +
                        " iterations (the time step is too large for this encounter, or the "
                        "velocities approach the speed of light)");
        }

        for (std::size_t i = 0; i < n; ++i) {
            bodies.vx()[i] = vnx_[i];
            bodies.vy()[i] = vny_[i];
            bodies.vz()[i] = vnz_[i];
            bodies.px()[i] += half * vnx_[i];
            bodies.py()[i] += half * vny_[i];
            bodies.pz()[i] += half * vnz_[i];
        }
    }

    /// Force evaluations used by the last step.
    int last_iterations() const { return iterations_; }
    /// Force evaluations used by all steps so far.
    std::size_t total_iterations() const { return total_iterations_; }

private:
    void save(const Bodies& b) {
        x0x_ = b.px();
        x0y_ = b.py();
        x0z_ = b.pz();
        v0x_ = b.vx();
        v0y_ = b.vy();
        v0z_ = b.vz();
    }
    void restore(Bodies& b) const {
        b.px() = x0x_;
        b.py() = x0y_;
        b.pz() = x0z_;
        b.vx() = v0x_;
        b.vy() = v0y_;
        b.vz() = v0z_;
    }

    int max_iterations_;
    double tolerance_;
    int iterations_ = 0;
    std::size_t total_iterations_ = 0;
    Accelerations acc_;
    std::vector<double> x0x_, x0y_, x0z_, v0x_, v0y_, v0z_, vnx_, vny_, vnz_;
};

}  // namespace eh
