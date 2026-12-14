// Spec 003, milestone 4: horizon radius and black-hole accretion (R8 to R10, A9, A10).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <random>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "io/scenario.hpp"
#include "physics/collisions.hpp"
#include "physics/post_newtonian.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"

using eh::BodyKind;

namespace {

/// Spacing of doubles at |x|.
double ulp(double x) { return std::nextafter(std::fabs(x), HUGE_VAL) - std::fabs(x); }

eh::GravityParams gravity(double G = 1.0) {
    eh::GravityParams g;
    g.G = G;
    g.threads = 1;
    return g;
}

}  // namespace

TEST_CASE("A9: the horizon radius is within 1 ulp of 2 G M / c^2", "[black_hole][A9]") {
    std::mt19937_64 rng(7);
    std::uniform_real_distribution<double> mant(0.5, 2.0);
    std::uniform_int_distribution<int> expo(-20, 20);
    for (int k = 0; k < 20000; ++k) {
        const double G = std::ldexp(mant(rng), expo(rng));
        const double M = std::ldexp(mant(rng), expo(rng));
        const double c = std::ldexp(mant(rng), expo(rng));
        const double got = eh::horizon_radius(G, M, c);
        // 2 G M / c^2 in long double is far more precise than a double ulp on x86; where
        // long double is a double, the bound below is still the natural check.
        const long double exact = 2.0L * G * M / (static_cast<long double>(c) * c);
        CHECK(std::fabs(static_cast<long double>(got) - exact) <= ulp(got));
    }
    CHECK(eh::horizon_radius(2.0, 50.0, 100.0) == 0.02);
}

TEST_CASE("The horizon radius rejects invalid input", "[black_hole][validation]") {
    CHECK_THROWS_AS(eh::horizon_radius(1.0, 0.0, 10.0), eh::ValidationError);
    CHECK_THROWS_AS(eh::horizon_radius(1.0, 1.0, 0.0), eh::ValidationError);
    CHECK_THROWS_AS(eh::horizon_radius(-1.0, 1.0, 10.0), eh::ValidationError);
    CHECK_THROWS_AS(eh::horizon_radius(1.0, 1.0, INFINITY), eh::ValidationError);
}

TEST_CASE("Absorption: the black hole survives, with summed mass and linear radius",
          "[black_hole][collisions][A10]") {
    const double c = 100.0;
    eh::Bodies b;
    b.add(1.0, {0.1, 0.2, 0.3}, {1, 2, 3}, 0.3);  // id 0: a heavier star ...
    const double mbh = 0.5;
    b.add(mbh, {0.2, 0.2, 0.3}, {-4, 0, 1}, eh::horizon_radius(1.0, mbh, c), BodyKind::BlackHole);  // id 1
    b.add(2.0, {50, 0, 0}, {0, 1, 0}, 0.1);  // id 2: far away
    eh::Vec3 momentum;
    double mass = 0.0;
    for (std::size_t i = 0; i < b.size(); ++i) {
        momentum += b.mass(i) * b.velocity(i);
        mass += b.mass(i);
    }

    eh::CollisionSystem system(eh::CollisionMethod::Direct, gravity(), c);
    CHECK(system.resolve(b).merges == 1);
    REQUIRE(b.size() == 2);
    CHECK(b.id(0) == 1);  // the black hole survives although it is lighter
    CHECK(b.is_black_hole(0));
    CHECK(b.mass(0) == 1.5);
    CHECK(b.radius(0) == eh::horizon_radius(1.0, 1.5, c));
    CHECK_FALSE(b.is_black_hole(1));

    eh::Vec3 momentum_after;
    double mass_after = 0.0;
    for (std::size_t i = 0; i < b.size(); ++i) {
        momentum_after += b.mass(i) * b.velocity(i);
        mass_after += b.mass(i);
    }
    CHECK(mass_after == Catch::Approx(mass).epsilon(1e-14));
    CHECK(std::sqrt(eh::norm2(momentum_after - momentum)) <= 1e-14 * std::sqrt(eh::norm2(momentum)));
}

TEST_CASE("Two black holes merge into the heavier one's id", "[black_hole][collisions]") {
    const double c = 10.0;
    eh::Bodies b;
    b.add(2.0, {0, 0, 0}, {}, eh::horizon_radius(1.0, 2.0, c), BodyKind::BlackHole);
    b.add(3.0, {0.05, 0, 0}, {}, eh::horizon_radius(1.0, 3.0, c), BodyKind::BlackHole);
    eh::CollisionSystem system(eh::CollisionMethod::Direct, gravity(), c);
    CHECK(system.resolve(b).merges == 1);
    REQUIRE(b.size() == 1);
    CHECK(b.id(0) == 1);
    CHECK(b.mass(0) == 5.0);
    CHECK(b.radius(0) == eh::horizon_radius(1.0, 5.0, c));
    CHECK(b.is_black_hole(0));
}

TEST_CASE("A black-hole merge without the speed of light is an error", "[black_hole][collisions]") {
    eh::Bodies b;
    b.add(1.0, {0, 0, 0}, {}, 0.5);
    b.add(1.0, {0.1, 0, 0}, {}, 0.5, BodyKind::BlackHole);
    eh::CollisionSystem system(eh::CollisionMethod::Direct, gravity());
    CHECK_THROWS_AS(system.resolve(b), eh::ValidationError);
}

TEST_CASE("A10: a star falling radially into a black hole is absorbed", "[black_hole][A10][integration]") {
    const eh::Scenario s = eh::parse_scenario(R"(
[simulation]
integrator = "pn_verlet"
speed_of_light = 100.0
dt = 1e-4
steps = 2500
collisions = true
diagnostics_interval = 100

[[body]]
mass = 100.0
position = [0, 0, 0]
black_hole = true

[[body]]
mass = 1.0
position = [1, 0, 0]
velocity = [0, 0, 0]
radius = 0.05
)");
    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.path();
    options.write_binary = false;
    options.write_csv = false;
    const eh::RunResult r = eh::run_simulation(s, options);

    CHECK(r.merges == 1);
    REQUIRE(r.final_bodies.size() == 1);
    CHECK(r.final_bodies.id(0) == 0);
    CHECK(r.final_bodies.is_black_hole(0));
    CHECK(r.final_bodies.mass(0) == 101.0);
    CHECK(r.final_bodies.radius(0) == eh::horizon_radius(1.0, 101.0, 100.0));
}
