#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "physics/force_model.hpp"
#include "physics/gravity.hpp"
#include "physics/integrators.hpp"

namespace eh {

namespace detail {
/// Throws ValidationError for a bad step or derivatives that were not primed.
void check_hermite_step(const Bodies& bodies, const Accelerations& acc, const Jerks& jerk,
                        double dt);
}  // namespace detail

/// Fourth-order Hermite predictor-corrector (Makino and Aarseth 1992, PEC mode),
/// spec 002 R7.
///
/// The step predicts positions and velocities from the accelerations and jerks,
/// evaluates the force model at the predicted state, then corrects with the
/// Hermite interpolation. The corrector also yields the snap and crackle
/// (second and third derivatives of the acceleration), which feed the Aarseth
/// time-step criterion (suggest_step). One force evaluation per step.
///
/// Contract: on entry `acc` and `jerk` hold the derivatives at the current
/// state (call `force.compute(bodies, acc, jerk)` first); on exit they hold the
/// derivatives evaluated at the predicted state, as is usual for PEC.
///
/// The scheme is not symplectic or time-reversible: it trades the long-term
/// energy behaviour of Verlet for accuracy and, with an adaptive step, for
/// robustness on eccentric orbits and close encounters.
///
/// Only force models that provide jerks (JerkForceModel) are accepted, so a
/// Barnes-Hut model is rejected at compile time (spec 002 R7).
class Hermite4 {
public:
    template <JerkForceModel F>
    void step(Bodies& bodies, Accelerations& acc, Jerks& jerk, const F& force, double dt) {
        detail::check_hermite_step(bodies, acc, jerk, dt);
        const std::size_t n = bodies.size();

        // Keep the derivatives at the start of the step; `acc` and `jerk` become
        // scratch buffers that receive the new ones.
        std::swap(acc, a0_);
        std::swap(jerk, j0_);

        const double dt2 = dt * dt;
        const double dt3 = dt2 * dt;
        const double dt4 = dt3 * dt;
        const double dt5 = dt4 * dt;

        // Predict.
        for (std::size_t i = 0; i < n; ++i) {
            bodies.px()[i] += dt * bodies.vx()[i] + dt2 / 2.0 * a0_.ax[i] + dt3 / 6.0 * j0_.ax[i];
            bodies.py()[i] += dt * bodies.vy()[i] + dt2 / 2.0 * a0_.ay[i] + dt3 / 6.0 * j0_.ay[i];
            bodies.pz()[i] += dt * bodies.vz()[i] + dt2 / 2.0 * a0_.az[i] + dt3 / 6.0 * j0_.az[i];
            bodies.vx()[i] += dt * a0_.ax[i] + dt2 / 2.0 * j0_.ax[i];
            bodies.vy()[i] += dt * a0_.ay[i] + dt2 / 2.0 * j0_.ay[i];
            bodies.vz()[i] += dt * a0_.az[i] + dt2 / 2.0 * j0_.az[i];
        }

        // Evaluate at the predicted state.
        force.compute(bodies, acc, jerk);

        // Correct, and keep snap and crackle for the time-step criterion.
        snap_.reset(n);
        crackle_.reset(n);
        for (std::size_t i = 0; i < n; ++i) {
            correct(bodies.px()[i], bodies.vx()[i], a0_.ax[i], acc.ax[i], j0_.ax[i], jerk.ax[i], dt,
                    dt2, dt3, dt4, dt5, snap_.ax[i], crackle_.ax[i]);
            correct(bodies.py()[i], bodies.vy()[i], a0_.ay[i], acc.ay[i], j0_.ay[i], jerk.ay[i], dt,
                    dt2, dt3, dt4, dt5, snap_.ay[i], crackle_.ay[i]);
            correct(bodies.pz()[i], bodies.vz()[i], a0_.az[i], acc.az[i], j0_.az[i], jerk.az[i], dt,
                    dt2, dt3, dt4, dt5, snap_.az[i], crackle_.az[i]);
        }
        have_snap_ = true;
    }

    /// Time step suggested by the Aarseth criterion for the current state:
    ///
    ///   dt = min_i sqrt( eta (|a||s| + |j|^2) / (|j||c| + |s|^2) )
    ///
    /// with the acceleration a, jerk j, snap s and crackle c of body i. Before
    /// the first step the snap and crackle are unknown and the estimate
    /// eta * min_i |a| / |j| is used instead. Bodies whose criterion is 0/0
    /// (for example one at rest with no neighbours) impose no limit; the result
    /// is +infinity when no body imposes one.
    /// Forgets the cached derivatives and the snap and crackle. Call it after the
    /// number of bodies changes (merges). Capacity is kept.
    void reset() {
        a0_.reset(0);
        j0_.reset(0);
        snap_.reset(0);
        crackle_.reset(0);
        have_snap_ = false;
    }

    double suggest_step(const Accelerations& acc, const Jerks& jerk, double eta) const {
        const std::size_t n = acc.size();
        double best = std::numeric_limits<double>::infinity();
        for (std::size_t i = 0; i < n; ++i) {
            const double a = norm(acc[i]);
            const double j = norm(jerk[i]);
            if (!have_snap_ || snap_.size() != n) {
                if (j > 0.0) best = std::min(best, eta * a / j);
                continue;
            }
            const double s = norm(snap_[i]);  // already extrapolated to the end of the step
            const double c = norm(crackle_[i]);
            const double num = a * s + j * j;
            const double den = j * c + s * s;
            if (den > 0.0 && num > 0.0) best = std::min(best, std::sqrt(eta * num / den));
        }
        return best;
    }

private:
    /// Hermite correction of one coordinate; also returns the snap (at the end
    /// of the step) and the crackle.
    static void correct(double& x, double& v, double a0, double a1, double j0, double j1,
                        double dt, double dt2, double dt3, double dt4, double dt5, double& snap,
                        double& crackle) {
        const double da = a0 - a1;
        const double a2 = (-6.0 * da - dt * (4.0 * j0 + 2.0 * j1)) / dt2;
        const double a3 = (12.0 * da + 6.0 * dt * (j0 + j1)) / dt3;
        v += a2 * dt3 / 6.0 + a3 * dt4 / 24.0;
        x += a2 * dt4 / 24.0 + a3 * dt5 / 120.0;
        snap = a2 + a3 * dt;  // snap extrapolated to the end of the step
        crackle = a3;
    }

    Accelerations a0_;  // accelerations at the start of the step (reused buffer)
    Jerks j0_;
    Accelerations snap_;
    Accelerations crackle_;
    bool have_snap_ = false;
};

/// Adaptive shared time step on top of Hermite4 (spec 002 R8, R9).
///
/// Every step uses the Aarseth criterion with accuracy parameter `eta`, never
/// exceeds `max_dt`, and advance_to() clips the last step so the requested time
/// is reached exactly. To avoid a tiny "sliver" step (the corrector divides by
/// dt^3, which amplifies round-off), a step that would leave less than its own
/// length afterwards is split into two equal halves instead.
class AdaptiveHermite4 {
public:
    /// `eta` and `max_dt` must be finite and positive.
    AdaptiveHermite4(double eta, double max_dt);

    /// Primes the derivatives and the first step. Call once before advance_to.
    template <JerkForceModel F>
    void start(const Bodies& bodies, Accelerations& acc, Jerks& jerk, const F& force,
               double start_time = 0.0) {
        bodies.validate();
        force.compute(bodies, acc, jerk);
        time_ = start_time;
        steps_ = 0;
        largest_ = 0.0;
        smallest_ = std::numeric_limits<double>::infinity();
        next_dt_ = std::min(max_dt_, hermite_.suggest_step(acc, jerk, eta_));
        started_ = true;
    }

    /// Advances to exactly `target_time` and returns the number of steps taken.
    /// Throws ValidationError if start() was not called or the target is in the
    /// past, and Error if the criterion demands a step below 1e-12 of `max_dt`
    /// (a singular encounter; use softening).
    template <JerkForceModel F>
    std::size_t advance_to(double target_time, Bodies& bodies, Accelerations& acc, Jerks& jerk,
                           const F& force) {
        return advance_to(target_time, bodies, acc, jerk, force,
                          [](const Bodies&) { return std::numeric_limits<double>::infinity(); });
    }

    /// Same, with an extra upper bound on every step: `step_limit(bodies)` returns
    /// the largest step allowed for the current state (+infinity for none), for
    /// example collision_step_limit.
    template <JerkForceModel F, class Limit>
    std::size_t advance_to(double target_time, Bodies& bodies, Accelerations& acc, Jerks& jerk,
                           const F& force, Limit&& step_limit) {
        check_target(target_time);
        std::size_t taken = 0;
        while (time_ < target_time) {
            step_toward(target_time, bodies, acc, jerk, force, step_limit);
            ++taken;
        }
        return taken;
    }

    /// Takes exactly one step towards `target_time` (never past it) and returns its
    /// length. Use it instead of advance_to when something must happen after every
    /// step, such as collision detection (spec 002 R12): call it in a loop while
    /// time() < target_time. Same errors as advance_to.
    template <JerkForceModel F, class Limit>
    double step_toward(double target_time, Bodies& bodies, Accelerations& acc, Jerks& jerk,
                       const F& force, Limit&& step_limit) {
        check_target(target_time);
        if (time_ >= target_time) return 0.0;

        const double wanted = std::min({next_dt_, max_dt_, static_cast<double>(step_limit(bodies))});
        if (!(wanted >= 1e-12 * max_dt_)) {
            throw Error("time step underflow: the step is limited to dt = " +
                        std::to_string(wanted) + " (a singular close encounter?)");
        }

        const double remaining = target_time - time_;
        double dt = wanted;
        bool reaches_target = false;
        if (dt >= remaining) {
            dt = remaining;
            reaches_target = true;
        } else if (dt > 0.5 * remaining) {
            dt = 0.5 * remaining;  // avoid a sliver step afterwards
        }

        hermite_.step(bodies, acc, jerk, force, dt);
        time_ = reaches_target ? target_time : time_ + dt;
        ++steps_;
        largest_ = std::max(largest_, dt);
        smallest_ = std::min(smallest_, dt);

        // After a step clipped well below the wanted one, the new criterion is
        // computed over a very short interval and is noisy: keep the previous one.
        if (dt >= 0.5 * wanted) {
            next_dt_ = std::min(max_dt_, hermite_.suggest_step(acc, jerk, eta_));
        } else {
            next_dt_ = wanted;
        }
        return dt;
    }

    /// Re-primes the derivatives for the current bodies without touching time or
    /// statistics. Call it after the bodies changed (merges and compaction).
    template <JerkForceModel F>
    void restart(const Bodies& bodies, Accelerations& acc, Jerks& jerk, const F& force) {
        if (!started_) throw ValidationError("adaptive stepper was not started");
        bodies.validate();
        hermite_.reset();
        force.compute(bodies, acc, jerk);
        next_dt_ = std::min(max_dt_, hermite_.suggest_step(acc, jerk, eta_));
    }

    double time() const { return time_; }
    std::size_t steps() const { return steps_; }
    double largest_step() const { return largest_; }
    double smallest_step() const { return smallest_; }
    double next_step() const { return next_dt_; }

private:
    void check_target(double target_time) const {
        if (!started_) throw ValidationError("adaptive stepper was not started");
        if (!std::isfinite(target_time) || target_time < time_) {
            throw ValidationError("target time must be finite and not before the current time");
        }
    }

    Hermite4 hermite_;
    double eta_;
    double max_dt_;
    double time_ = 0.0;
    double next_dt_ = 0.0;
    std::size_t steps_ = 0;
    double largest_ = 0.0;
    double smallest_ = std::numeric_limits<double>::infinity();
    bool started_ = false;
};

}  // namespace eh
