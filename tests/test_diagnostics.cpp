#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "physics/diagnostics.hpp"

using Catch::Approx;
using eh::Bodies;
using eh::GravityParams;
using eh::Vec3;

TEST_CASE("Diagnostics of two bodies match hand-computed values", "[diagnostics]") {
    Bodies b;
    b.add(2.0, {0, 0, 0}, {0, 1, 0});
    b.add(3.0, {4, 0, 0}, {0, -1, 0});

    const auto d = eh::compute_diagnostics(b, GravityParams{});

    CHECK(d.kinetic_energy == Approx(0.5 * 2 * 1 + 0.5 * 3 * 1));  // 2.5
    CHECK(d.potential_energy == Approx(-2.0 * 3.0 / 4.0));         // -1.5
    CHECK(d.total_energy == Approx(1.0));
    CHECK(d.momentum.y == Approx(2.0 - 3.0));
    // L = sum m r x v: only body 2 contributes, (4,0,0) x (0,-1,0) = (0,0,-4), times m=3.
    CHECK(d.angular_momentum.z == Approx(-12.0));
}

TEST_CASE("Softened potential matches the softened force model", "[diagnostics]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(1.0, {2, 0, 0}, {});

    GravityParams p;
    p.softening = 1.5;
    const auto d = eh::compute_diagnostics(b, p);
    CHECK(d.potential_energy == Approx(-1.0 / std::sqrt(4.0 + 2.25)));
}

TEST_CASE("G scales the potential energy", "[diagnostics]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(1.0, {1, 0, 0}, {});

    GravityParams p;
    p.G = 6.0;
    CHECK(eh::compute_diagnostics(b, p).potential_energy == Approx(-6.0));
}

TEST_CASE("Coincident bodies without softening do not produce NaN", "[diagnostics]") {
    Bodies b;
    b.add(1.0, {1, 1, 1}, {});
    b.add(1.0, {1, 1, 1}, {});
    CHECK(std::isfinite(eh::compute_diagnostics(b, GravityParams{}).total_energy));
}

TEST_CASE("Relative energy drift", "[diagnostics]") {
    CHECK(eh::relative_energy_drift(-2.0, -2.002) == Approx(1e-3));
    CHECK(eh::relative_energy_drift(4.0, 3.0) == Approx(0.25));
    CHECK(eh::relative_energy_drift(0.0, 0.5) == Approx(0.5));
}
