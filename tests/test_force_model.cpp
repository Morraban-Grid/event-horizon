// Force model abstraction (spec 002: R1, A18).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <numbers>

#include "core/error.hpp"
#include "physics/diagnostics.hpp"
#include "physics/force_model.hpp"
#include "physics/integrators.hpp"
#include "random_helpers.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::Bodies;
using eh::DirectForce;
using eh::GravityParams;
using eh::Leapfrog;
using eh::VelocityVerlet;

namespace {

/// A user-defined model: isotropic harmonic oscillator, a = -k x.
struct HarmonicForce {
    double k = 1.0;
    void compute(const Bodies& bodies, Accelerations& out) const {
        out.reset(bodies.size());
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            out.ax[i] = -k * bodies.px()[i];
            out.ay[i] = -k * bodies.py()[i];
            out.az[i] = -k * bodies.pz()[i];
        }
    }
};

struct NotAForce {};
struct WrongSignature {
    void compute(Bodies&) const {}
};

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

}  // namespace

TEST_CASE("The ForceModel concept accepts and rejects the right types", "[force-model]") {
    STATIC_REQUIRE(eh::ForceModel<DirectForce>);
    STATIC_REQUIRE(eh::ForceModel<HarmonicForce>);
    STATIC_REQUIRE_FALSE(eh::ForceModel<NotAForce>);
    STATIC_REQUIRE_FALSE(eh::ForceModel<WrongSignature>);
    STATIC_REQUIRE_FALSE(eh::ForceModel<GravityParams>);
    // No jerk-capable model exists yet (arrives with Hermite4).
    STATIC_REQUIRE_FALSE(eh::JerkForceModel<HarmonicForce>);
}

TEST_CASE("DirectForce matches compute_accelerations bit for bit", "[force-model]") {
    const Bodies bodies = eh::testing::make_cluster(500, 4);
    GravityParams params;
    params.softening = 0.05;
    params.G = 1.5;
    params.threads = 2;

    Accelerations expected;
    eh::compute_accelerations(bodies, params, expected);

    const DirectForce force(params);
    Accelerations got;
    force.compute(bodies, got);

    CHECK(same_bits(got.ax, expected.ax));
    CHECK(same_bits(got.ay, expected.ay));
    CHECK(same_bits(got.az, expected.az));
    CHECK(force.params().G == 1.5);
}

TEST_CASE("DirectForce reports invalid parameters when computing", "[force-model][validation]") {
    GravityParams bad;
    bad.softening = -1.0;
    const DirectForce force(bad);
    Bodies bodies;
    bodies.add(1.0, {}, {});
    Accelerations acc;
    CHECK_THROWS_AS(force.compute(bodies, acc), eh::ValidationError);
}

TEMPLATE_TEST_CASE("Passing GravityParams or DirectForce gives identical trajectories",
                   "[force-model][integrators]", Leapfrog, VelocityVerlet) {
    GravityParams params;
    params.softening = 0.05;

    auto run = [&](bool use_force_object) {
        Bodies bodies = eh::testing::make_cluster(300, 8);
        const DirectForce force(params);
        Accelerations acc;
        force.compute(bodies, acc);
        TestType integrator;
        for (int i = 0; i < 25; ++i) {
            if (use_force_object) {
                integrator.step(bodies, acc, force, 1e-3);
            } else {
                integrator.step(bodies, acc, params, 1e-3);
            }
        }
        return bodies;
    };

    const Bodies a = run(true);
    const Bodies b = run(false);
    CHECK(same_bits(a.px(), b.px()));
    CHECK(same_bits(a.py(), b.py()));
    CHECK(same_bits(a.vz(), b.vz()));
}

TEMPLATE_TEST_CASE("Integrators work with a user-defined force model",
                   "[force-model][integrators]", Leapfrog, VelocityVerlet) {
    // Harmonic oscillator with k = 1: x(t) = cos(t), period 2 pi.
    Bodies bodies;
    bodies.add(1.0, {1, 0, 0}, {0, 0, 0});
    const HarmonicForce force;
    Accelerations acc;
    force.compute(bodies, acc);

    TestType integrator;
    constexpr int kSteps = 500;
    const double dt = std::numbers::pi / kSteps;  // half a period
    for (int i = 0; i < kSteps; ++i) integrator.step(bodies, acc, force, dt);

    CHECK(bodies.position(0).x == Approx(-1.0).margin(1e-4));
    CHECK(std::abs(bodies.velocity(0).x) < 1e-3);

    // Energy of the oscillator, 0.5 v^2 + 0.5 x^2, is conserved.
    const double energy = 0.5 * eh::norm2(bodies.velocity(0)) + 0.5 * eh::norm2(bodies.position(0));
    CHECK(energy == Approx(0.5).epsilon(1e-5));
}
