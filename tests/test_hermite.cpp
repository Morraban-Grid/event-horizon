// Fourth-order integrators and adaptive stepping (spec 002: A7 to A11).

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>
#include <vector>

#include "core/error.hpp"
#include "orbit_helpers.hpp"
#include "physics/barnes_hut.hpp"
#include "physics/diagnostics.hpp"
#include "physics/hermite.hpp"
#include "physics/integrators.hpp"
#include "random_helpers.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::Bodies;
using eh::DirectForce;
using eh::GravityParams;
using eh::Jerks;
using eh::Vec3;
using eh::testing::TwoBodyCircular;
using eh::testing::TwoBodyEccentric;

namespace {

/// Distance between body 2 after exactly one period and where it started.
template <class Integrator>
double yoshida_like_error(int steps) {
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const GravityParams params;
    const DirectForce force(params);
    const Vec3 start = sys.bodies.position(1);
    Accelerations acc;
    force.compute(sys.bodies, acc);
    Integrator integrator;
    const double dt = sys.period / steps;
    for (int i = 0; i < steps; ++i) integrator.step(sys.bodies, acc, force, dt);
    return eh::norm(sys.bodies.position(1) - start);
}

double hermite_error(int steps) {
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const DirectForce force;
    const Vec3 start = sys.bodies.position(1);
    Accelerations acc;
    Jerks jerk;
    force.compute(sys.bodies, acc, jerk);
    eh::Hermite4 integrator;
    const double dt = sys.period / steps;
    for (int i = 0; i < steps; ++i) integrator.step(sys.bodies, acc, jerk, force, dt);
    return eh::norm(sys.bodies.position(1) - start);
}

}  // namespace

TEST_CASE("A7: Yoshida4 is fourth order", "[yoshida][A7]") {
    const double coarse = yoshida_like_error<eh::Yoshida4>(100);
    const double fine = yoshida_like_error<eh::Yoshida4>(200);
    INFO("errors " << coarse << " -> " << fine << ", ratio " << coarse / fine);
    CHECK(coarse / fine > 14.0);
    CHECK(coarse / fine < 18.0);
}

TEST_CASE("A7: Hermite4 is fourth order", "[hermite][A7]") {
    const double coarse = hermite_error(100);
    const double fine = hermite_error(200);
    INFO("errors " << coarse << " -> " << fine << ", ratio " << coarse / fine);
    CHECK(coarse / fine > 14.0);
    CHECK(coarse / fine < 18.0);
}

TEST_CASE("Yoshida4 weights sum to one and cancel the cubic term", "[yoshida]") {
    using eh::Yoshida4;
    CHECK(2.0 * Yoshida4::kW1 + Yoshida4::kW0 == Approx(1.0).epsilon(1e-15));
    CHECK(2.0 * std::pow(Yoshida4::kW1, 3) + std::pow(Yoshida4::kW0, 3) == Approx(0.0).margin(1e-14));
    CHECK(Yoshida4::kW0 < 0.0);  // the middle sub-step goes backwards
}

TEST_CASE("A8: Yoshida4 drifts less than Velocity Verlet at the same step", "[yoshida][A8]") {
    // Spec 001 A1 orbit (mass ratio 1:1000), 100 orbits, dt = T / 100.
    auto worst_drift = [](auto integrator) {
        TwoBodyCircular sys(1000.0, 1.0, 1.0);
        const GravityParams params;
        const DirectForce force(params);
        Accelerations acc;
        force.compute(sys.bodies, acc);
        const double e0 = eh::compute_diagnostics(sys.bodies, params).total_energy;
        const double dt = sys.period / 100.0;
        double worst = 0.0;
        for (int orbit = 0; orbit < 100; ++orbit) {
            for (int s = 0; s < 100; ++s) integrator.step(sys.bodies, acc, force, dt);
            const double e = eh::compute_diagnostics(sys.bodies, params).total_energy;
            worst = std::max(worst, eh::relative_energy_drift(e0, e));
        }
        return worst;
    };

    const double verlet = worst_drift(eh::VelocityVerlet{});
    const double yoshida = worst_drift(eh::Yoshida4{});
    INFO("A8 measured: Velocity Verlet " << verlet << ", Yoshida4 " << yoshida);
    CHECK(yoshida < verlet);
}

TEST_CASE("Yoshida4 works with Barnes-Hut forces", "[yoshida]") {
    Bodies bodies = eh::testing::make_cluster(300, 5);
    GravityParams p;
    p.softening = 0.05;
    const eh::BarnesHutForce force(p, 0.5);
    Accelerations acc;
    force.compute(bodies, acc);

    const auto start = eh::compute_diagnostics(bodies, p);
    eh::Yoshida4 integrator;
    for (int i = 0; i < 50; ++i) integrator.step(bodies, acc, force, 1e-3);
    const auto end = eh::compute_diagnostics(bodies, p);
    CHECK(eh::relative_energy_drift(start.total_energy, end.total_energy) < 1e-2);
}

TEST_CASE("Hermite4 rejects bad steps and unprimed derivatives", "[hermite][validation]") {
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const DirectForce force;
    Accelerations acc;
    Jerks jerk;
    eh::Hermite4 integrator;

    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, jerk, force, 0.01), eh::ValidationError);
    force.compute(sys.bodies, acc, jerk);
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, jerk, force, 0.0), eh::ValidationError);
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, jerk, force, -1.0), eh::ValidationError);
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, jerk, force, std::nan("")), eh::ValidationError);
    CHECK_NOTHROW(integrator.step(sys.bodies, acc, jerk, force, 0.01));

    Jerks wrong_size;  // jerk not primed although acc is
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, wrong_size, force, 0.01), eh::ValidationError);
}

TEST_CASE("Hermite4 keeps derivatives consistent after a step", "[hermite]") {
    TwoBodyCircular sys(1.0, 0.5, 1.0);
    const DirectForce force;
    Accelerations acc;
    Jerks jerk;
    force.compute(sys.bodies, acc, jerk);
    eh::Hermite4 integrator;
    for (int i = 0; i < 20; ++i) integrator.step(sys.bodies, acc, jerk, force, 0.01);

    // PEC leaves the derivatives of the *predicted* state, which differs from the
    // corrected state only at fifth order in dt.
    Accelerations fresh_acc;
    Jerks fresh_jerk;
    force.compute(sys.bodies, fresh_acc, fresh_jerk);
    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(eh::norm(acc[i] - fresh_acc[i]) < 1e-8 * eh::norm(fresh_acc[i]));
        CHECK(eh::norm(jerk[i] - fresh_jerk[i]) < 1e-6 * eh::norm(fresh_jerk[i]));
    }
}

TEST_CASE("The Aarseth criterion gives a sensible first step", "[hermite][adaptive]") {
    // Circular orbit: |a| / |j| = 1 / omega, so eta |a| / |j| = eta / omega.
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const DirectForce force;
    Accelerations acc;
    Jerks jerk;
    force.compute(sys.bodies, acc, jerk);

    const eh::Hermite4 integrator;
    const double omega = 2.0 * std::numbers::pi / sys.period;
    CHECK(integrator.suggest_step(acc, jerk, 0.02) == Approx(0.02 / omega).epsilon(1e-9));

    // A single body at rest has no criterion: no limit.
    Bodies alone;
    alone.add(1.0, {}, {});
    Accelerations a1;
    Jerks j1;
    force.compute(alone, a1, j1);
    CHECK(std::isinf(integrator.suggest_step(a1, j1, 0.02)));
}

TEST_CASE("Adaptive stepper validates its inputs", "[hermite][adaptive][validation]") {
    CHECK_THROWS_AS(eh::AdaptiveHermite4(0.0, 1.0), eh::ValidationError);
    CHECK_THROWS_AS(eh::AdaptiveHermite4(-0.1, 1.0), eh::ValidationError);
    CHECK_THROWS_AS(eh::AdaptiveHermite4(0.02, 0.0), eh::ValidationError);
    CHECK_THROWS_AS(eh::AdaptiveHermite4(std::nan(""), 1.0), eh::ValidationError);

    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const DirectForce force;
    Accelerations acc;
    Jerks jerk;
    eh::AdaptiveHermite4 stepper(0.02, 0.1);

    CHECK_THROWS_AS(stepper.advance_to(1.0, sys.bodies, acc, jerk, force), eh::ValidationError);
    stepper.start(sys.bodies, acc, jerk, force);
    CHECK_NOTHROW(stepper.advance_to(0.5, sys.bodies, acc, jerk, force));
    CHECK_THROWS_AS(stepper.advance_to(0.1, sys.bodies, acc, jerk, force), eh::ValidationError);
    CHECK_THROWS_AS(stepper.advance_to(std::nan(""), sys.bodies, acc, jerk, force),
                    eh::ValidationError);
    CHECK(stepper.advance_to(0.5, sys.bodies, acc, jerk, force) == 0);  // already there
}

TEST_CASE("A10: adaptive runs hit every output time exactly and respect max_dt", "[hermite][adaptive][A10]") {
    TwoBodyEccentric sys(1.0, 0.3, 1.0, 0.6);
    const DirectForce force;
    Accelerations acc;
    Jerks jerk;
    const double max_dt = 0.05;
    eh::AdaptiveHermite4 stepper(0.02, max_dt);
    stepper.start(sys.bodies, acc, jerk, force);

    // Irregular targets, including two that are closer together than a step.
    const std::vector<double> targets = {0.37, 1.0, 1.0001, 1.5, 2.9999, 3.0, 7.123456789, 10.0};
    for (double target : targets) {
        stepper.advance_to(target, sys.bodies, acc, jerk, force);
        CHECK(stepper.time() == target);  // bitwise: the last step is clipped to land exactly
    }
    CHECK(stepper.largest_step() <= max_dt);
    CHECK(stepper.smallest_step() > 0.0);
    CHECK(stepper.steps() > targets.size());
}

TEST_CASE("A9: adaptive Hermite4 on an e = 0.9 Kepler orbit", "[hermite][adaptive][A9]") {
    const double m1 = 1.0;
    const double m2 = 0.3;
    constexpr int kOrbits = 100;
    const GravityParams params;
    const DirectForce force(params);

    struct Outcome {
        double worst_drift;
        std::size_t steps;
        double drift_after_one_orbit;
    };
    auto run_hermite = [&](double eta) {
        TwoBodyEccentric sys(m1, m2, 1.0, 0.9);
        Accelerations acc;
        Jerks jerk;
        eh::AdaptiveHermite4 stepper(eta, sys.period / 20.0);
        stepper.start(sys.bodies, acc, jerk, force);
        const double e0 = eh::compute_diagnostics(sys.bodies, params).total_energy;
        Outcome out{0.0, 0, 0.0};
        for (int k = 1; k <= kOrbits * 10; ++k) {
            stepper.advance_to(k * sys.period / 10.0, sys.bodies, acc, jerk, force);
            const double d =
                eh::relative_energy_drift(e0, eh::compute_diagnostics(sys.bodies, params).total_energy);
            out.worst_drift = std::max(out.worst_drift, d);
            if (k == 10) out.drift_after_one_orbit = d;
        }
        out.steps = stepper.steps();
        return out;
    };

    const Outcome standard = run_hermite(0.02);  // the default eta
    const Outcome fine = run_hermite(0.005);
    INFO("eta 0.02:  drift " << standard.worst_drift << ", " << standard.steps << " steps");
    INFO("eta 0.005: drift " << fine.worst_drift << ", " << fine.steps << " steps");

    // Accuracy is controlled by eta: a 4x smaller eta cuts the error by far more than 4x.
    CHECK(standard.worst_drift < 5e-3);
    CHECK(fine.worst_drift < 2e-4);
    CHECK(fine.worst_drift < standard.worst_drift / 20.0);

    // Hermite is not symplectic: the energy error grows linearly with the number of
    // orbits (it does not stay bounded like Verlet or Yoshida4).
    CHECK(standard.worst_drift > 20.0 * standard.drift_after_one_orbit);

    // Efficiency: fixed-step Velocity Verlet needs many more steps for the same error.
    std::size_t verlet_steps_needed = 0;
    const double e0 = eh::compute_diagnostics(TwoBodyEccentric(m1, m2, 1.0, 0.9).bodies, params).total_energy;
    for (int per_orbit = 500; per_orbit <= 64000; per_orbit *= 2) {
        TwoBodyEccentric v(m1, m2, 1.0, 0.9);
        Accelerations vacc;
        force.compute(v.bodies, vacc);
        eh::VelocityVerlet verlet;
        const double dt = v.period / per_orbit;
        double worst = 0.0;
        for (int orbit = 0; orbit < kOrbits; ++orbit) {
            for (int s = 0; s < per_orbit; ++s) {
                verlet.step(v.bodies, vacc, force, dt);
                if (s % 25 == 0) {
                    const double e = eh::compute_diagnostics(v.bodies, params).total_energy;
                    worst = std::max(worst, eh::relative_energy_drift(e0, e));
                }
            }
        }
        if (worst <= standard.worst_drift) {
            verlet_steps_needed = static_cast<std::size_t>(per_orbit) * kOrbits;
            break;
        }
    }
    INFO("Velocity Verlet needs " << verlet_steps_needed << " steps for the same error");
    REQUIRE(verlet_steps_needed != 0);  // it does reach it within 64,000 steps per orbit
    CHECK(standard.steps * 10 < verlet_steps_needed);
}
