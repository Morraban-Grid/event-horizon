#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "core/error.hpp"
#include "orbit_helpers.hpp"
#include "physics/diagnostics.hpp"
#include "physics/integrators.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::GravityParams;
using eh::Leapfrog;
using eh::ValidationError;
using eh::VelocityVerlet;
using eh::Vec3;
using eh::testing::TwoBodyCircular;

namespace {

/// Integrates exactly one orbital period with `steps` steps and returns the
/// distance between the final and the initial position of body 2.
template <class Integrator>
double position_error_after_one_orbit(int steps) {
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const GravityParams params;
    const Vec3 start = sys.bodies.position(1);
    Accelerations acc;
    eh::compute_accelerations(sys.bodies, params, acc);

    Integrator integrator;
    const double dt = sys.period / steps;
    for (int i = 0; i < steps; ++i) integrator.step(sys.bodies, acc, params, dt);
    return eh::norm(sys.bodies.position(1) - start);
}

}  // namespace

TEMPLATE_TEST_CASE("Integrators are second order", "[integrators]", Leapfrog, VelocityVerlet) {
    const double coarse = position_error_after_one_orbit<TestType>(100);
    const double fine = position_error_after_one_orbit<TestType>(200);

    // Halving dt must reduce the error by about 2^2 = 4.
    const double ratio = coarse / fine;
    CHECK(ratio > 3.5);
    CHECK(ratio < 4.5);
}

TEMPLATE_TEST_CASE("Integrators reject bad steps and unprimed accelerations", "[integrators][validation]",
                   Leapfrog, VelocityVerlet) {
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const GravityParams params;
    Accelerations acc;
    TestType integrator;

    // Not primed yet.
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, params, 0.01), ValidationError);

    eh::compute_accelerations(sys.bodies, params, acc);
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, params, 0.0), ValidationError);
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, params, -0.1), ValidationError);
    CHECK_THROWS_AS(integrator.step(sys.bodies, acc, params, std::nan("")), ValidationError);
    CHECK_NOTHROW(integrator.step(sys.bodies, acc, params, 0.01));
}

TEST_CASE("Leapfrog and Velocity Verlet agree for a fixed step", "[integrators]") {
    TwoBodyCircular a(1.0, 0.3, 1.0);
    TwoBodyCircular b(1.0, 0.3, 1.0);
    const GravityParams params;
    Accelerations acc_a;
    Accelerations acc_b;
    eh::compute_accelerations(a.bodies, params, acc_a);
    eh::compute_accelerations(b.bodies, params, acc_b);

    Leapfrog lf;
    VelocityVerlet vv;
    const double dt = a.period / 500;
    for (int i = 0; i < 2000; ++i) {
        lf.step(a.bodies, acc_a, params, dt);
        vv.step(b.bodies, acc_b, params, dt);
    }

    for (std::size_t i = 0; i < 2; ++i) {
        CHECK(eh::norm(a.bodies.position(i) - b.bodies.position(i)) < 1e-10);
        CHECK(eh::norm(a.bodies.velocity(i) - b.bodies.velocity(i)) < 1e-10);
    }
}

TEMPLATE_TEST_CASE("Integrators keep acceleration state consistent", "[integrators]", Leapfrog,
                   VelocityVerlet) {
    TwoBodyCircular sys(1.0, 1.0, 1.0);
    const GravityParams params;
    Accelerations acc;
    eh::compute_accelerations(sys.bodies, params, acc);

    TestType integrator;
    for (int i = 0; i < 10; ++i) integrator.step(sys.bodies, acc, params, 0.01);

    // After a step, `acc` must equal the accelerations at the new positions.
    Accelerations fresh;
    eh::compute_accelerations(sys.bodies, params, fresh);
    for (std::size_t i = 0; i < 2; ++i) CHECK(eh::norm(acc[i] - fresh[i]) < 1e-14);
}
