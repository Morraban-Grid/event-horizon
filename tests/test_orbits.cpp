// Physical validation against analytic solutions (spec 001: A1, A2, A4).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>

#include "orbit_helpers.hpp"
#include "physics/diagnostics.hpp"
#include "physics/integrators.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::GravityParams;
using eh::Leapfrog;
using eh::VelocityVerlet;
using eh::testing::TwoBodyCircular;

TEMPLATE_TEST_CASE("A1: energy drift over 1000 circular orbits", "[orbits][A1]", Leapfrog,
                   VelocityVerlet) {
    TwoBodyCircular sys(1000.0, 1.0, 1.0);  // mass ratio 1:1000
    const GravityParams params;
    Accelerations acc;
    eh::compute_accelerations(sys.bodies, params, acc);

    const auto initial = eh::compute_diagnostics(sys.bodies, params);
    TestType integrator;
    const double dt = sys.period / 1000.0;

    double worst_drift = 0.0;
    for (int orbit = 0; orbit < 1000; ++orbit) {
        for (int s = 0; s < 1000; ++s) integrator.step(sys.bodies, acc, params, dt);
        const auto d = eh::compute_diagnostics(sys.bodies, params);
        worst_drift = std::max(worst_drift, eh::relative_energy_drift(initial.total_energy, d.total_energy));
    }

    CHECK(worst_drift < 1e-6);

    // A4: momentum and angular momentum are conserved.
    const auto final_d = eh::compute_diagnostics(sys.bodies, params);
    double momentum_scale = 0.0;
    for (std::size_t i = 0; i < sys.bodies.size(); ++i) {
        momentum_scale += sys.bodies.mass(i) * eh::norm(sys.bodies.velocity(i));
    }
    CHECK(eh::norm(final_d.momentum) < 1e-10 * momentum_scale);
    const double l0 = eh::norm(initial.angular_momentum);
    CHECK(eh::norm(final_d.angular_momentum - initial.angular_momentum) < 1e-10 * l0);
}

TEMPLATE_TEST_CASE("A2: orbital period obeys Kepler's third law", "[orbits][A2]", Leapfrog,
                   VelocityVerlet) {
    // Different separations and mass ratios; T = 2 pi sqrt(a^3 / (G M)).
    struct Case {
        double m1, m2, a;
    };
    const Case cases[] = {{1.0, 1.0, 1.0}, {1000.0, 1.0, 1.0}, {5.0, 2.0, 3.0}, {1.0, 0.01, 0.25}};

    for (const auto& c : cases) {
        TwoBodyCircular sys(c.m1, c.m2, c.a);
        const GravityParams params;
        Accelerations acc;
        eh::compute_accelerations(sys.bodies, params, acc);

        TestType integrator;
        const double dt = sys.period / 1000.0;

        // Track the unwrapped phase of the separation vector for one analytic period.
        double phase = 0.0;
        double prev = std::atan2(0.0, 1.0);
        for (int s = 0; s < 1000; ++s) {
            integrator.step(sys.bodies, acc, params, dt);
            const auto sep = sys.bodies.position(1) - sys.bodies.position(0);
            const double angle = std::atan2(sep.y, sep.x);
            double delta = angle - prev;
            if (delta < -std::numbers::pi) delta += 2.0 * std::numbers::pi;
            if (delta > std::numbers::pi) delta -= 2.0 * std::numbers::pi;
            phase += delta;
            prev = angle;
        }

        // After exactly one Kepler period the phase must have advanced by 2 pi.
        CHECK(phase == Approx(2.0 * std::numbers::pi).epsilon(1e-4));
    }
}
