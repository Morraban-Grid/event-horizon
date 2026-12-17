// Spec 003, milestone 4: horizon radius and black-hole accretion (R8 to R10, A9, A10).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <random>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "io/scenario.hpp"
#include "physics/collisions.hpp"
#include "physics/diagnostics.hpp"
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
        // |got - 2GM/c^2| <= ulp(got), multiplied through by c^2 and evaluated with
        // error-free products. No long double: it is only 64 bits with MSVC and on ARM Macs.
        const double gm = 2.0 * G * M, gm_low = std::fma(2.0 * G, M, -gm);
        const double c2 = c * c, c2_low = std::fma(c, c, -c2);
        const double residual = std::fma(got, c2, -gm) + (got * c2_low - gm_low);
        CHECK(std::fabs(residual) <= ulp(got) * c2);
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

TEST_CASE("A12: d / r_s and v / c diagnostics and the validity warning", "[black_hole][A12]") {
    const double c = 100.0;
    const eh::GravityParams g = gravity();
    eh::Bodies b;
    const double rs = eh::horizon_radius(1.0, 50.0, c);  // 0.01
    b.add(50.0, {0, 0, 0}, {0, 0, 0}, rs, BodyKind::BlackHole);
    b.add(1.0, {0.5, 0, 0}, {0, 20, 0}, 0.0);  // d / r_s = 50, v / c = 0.2
    b.add(1.0, {0, 0.25, 0}, {0, 0, 10}, 0.0);  // d / r_s = 25, v / c = 0.1
    const eh::Diagnostics d = eh::compute_post_newtonian_diagnostics(b, g, c);
    CHECK(d.min_d_over_rs == Catch::Approx(25.0).epsilon(1e-14));
    CHECK(d.max_v_over_c == Catch::Approx(0.2).epsilon(1e-14));

    eh::Bodies none;  // no black hole: the ratio is infinite
    none.add(1.0, {0, 0, 0}, {30, 0, 0});
    none.add(1.0, {1, 0, 0}, {0, 0, 0});
    const eh::Diagnostics n = eh::compute_post_newtonian_diagnostics(none, g, c);
    CHECK(std::isinf(n.min_d_over_rs));
    CHECK(n.max_v_over_c == Catch::Approx(0.3).epsilon(1e-14));

    eh::RunResult r;
    CHECK(eh::post_newtonian_validity_warning(r).empty());
    r.min_d_over_rs = 10.0;  // at the threshold: no warning
    r.max_v_over_c = 0.3;
    CHECK(eh::post_newtonian_validity_warning(r).empty());
    r.min_d_over_rs = 9.99;
    CHECK(eh::post_newtonian_validity_warning(r).find("horizon radii") != std::string::npos);
    r.min_d_over_rs = 50.0;
    r.max_v_over_c = 0.31;
    CHECK(eh::post_newtonian_validity_warning(r).find("v / c") != std::string::npos);
}

namespace {

/// A black hole with stars on bound, mostly eccentric orbits, so several fall in.
std::string accretion_scenario(int threads) {
    std::mt19937_64 rng(2024);
    std::uniform_real_distribution<double> u(-1.0, 1.0);
    std::string text =
        "[simulation]\nintegrator = \"pn_verlet\"\nspeed_of_light = 50.0\ndt = 2e-4\nsteps = 1500\n"
        "collisions = true\nsoftening = 0.0\nthreads = " + std::to_string(threads) +
        "\ndiagnostics_interval = 250\n\n"
        "[[body]]\nmass = 100.0\nposition = [0,0,0]\nblack_hole = true\n";
    for (int i = 0; i < 40; ++i) {
        const double x = u(rng), y = u(rng), z = u(rng);
        const double r = std::sqrt(x * x + y * y + z * z) + 0.3;  // 0.3 .. 2.0 from the hole
        // Sub-circular speed in a random direction: orbits plunge close to the hole.
        const double vs = 3.0 * std::sqrt(100.0 / r) * 0.25;
        text += "[[body]]\nmass = 0.01\nposition = [" + std::to_string(x * r) + "," +
                std::to_string(y * r) + "," + std::to_string(z * r) + "]\nvelocity = [" +
                std::to_string(u(rng) * vs) + "," + std::to_string(u(rng) * vs) + "," +
                std::to_string(u(rng) * vs) + "]\nradius = 0.02\n";
    }
    return text;
}

eh::RunResult run_accretion(int threads) {
    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.path();
    options.write_binary = false;
    options.write_csv = false;
    return eh::run_simulation(eh::parse_scenario(accretion_scenario(threads)), options);
}

}  // namespace

TEST_CASE("A11: accretion is bitwise identical for 1, 2 and 4 threads", "[black_hole][A11][determinism]") {
    const eh::RunResult ref = run_accretion(1);
    CHECK(ref.merges >= 1);  // the test is meaningless if nothing is absorbed
    CHECK(ref.final_bodies.is_black_hole(0));
    for (const int threads : {2, 4}) {
        const eh::RunResult r = run_accretion(threads);
        REQUIRE(r.merges == ref.merges);
        REQUIRE(r.final_bodies.size() == ref.final_bodies.size());
        for (std::size_t i = 0; i < ref.final_bodies.size(); ++i) {
            CHECK(r.final_bodies.id(i) == ref.final_bodies.id(i));
            CHECK(r.final_bodies.kind(i) == ref.final_bodies.kind(i));
            CHECK(r.final_bodies.mass(i) == ref.final_bodies.mass(i));
            CHECK(r.final_bodies.radius(i) == ref.final_bodies.radius(i));
            CHECK(r.final_bodies.position(i).x == ref.final_bodies.position(i).x);
            CHECK(r.final_bodies.position(i).y == ref.final_bodies.position(i).y);
            CHECK(r.final_bodies.velocity(i).z == ref.final_bodies.velocity(i).z);
        }
        CHECK(r.lost_energy == ref.lost_energy);
    }
}

TEST_CASE("A17: merges do not move the 1PN energy plus lost_energy", "[black_hole][collisions][A17]") {
    const double c = 20.0;
    const eh::GravityParams g = gravity();
    eh::Bodies b;
    std::size_t expected_merges = 0;

    b.add(100.0, {0, 0, 0}, {0.1, -0.2, 0.3}, eh::horizon_radius(1.0, 100.0, c), BodyKind::BlackHole);
    b.add(3.0, {6, 1, 0}, {-1, 2, 0.5}, 0.1);    // bystander
    b.add(2.0, {-5, 3, 2}, {0.5, -1, 1}, 0.1);   // bystander
    SECTION("one absorption") {
        b.add(1.0, {0.55, 0, 0}, {-5, 3, 1}, 0.1);
        expected_merges = 1;
    }
    SECTION("two ordinary bodies") {
        b.add(1.0, {2, -2, 1}, {2, 0, 1}, 0.2);
        b.add(0.5, {2.1, -2, 1}, {-2, 1, 0}, 0.2);
        expected_merges = 1;
    }
    SECTION("an absorption and an ordinary merge in the same stage") {
        b.add(1.0, {0.55, 0, 0}, {-5, 3, 1}, 0.1);
        b.add(1.0, {2, -2, 1}, {2, 0, 1}, 0.2);
        b.add(0.5, {2.1, -2, 1}, {-2, 1, 0}, 0.2);
        expected_merges = 2;
    }

    const double before = eh::compute_post_newtonian_diagnostics(b, g, c).pn_energy;
    eh::CollisionSystem system(eh::CollisionMethod::Direct, g, c);
    const eh::MergeReport report = system.resolve(b);
    REQUIRE(report.merges == expected_merges);
    const double after = eh::compute_post_newtonian_diagnostics(b, g, c).pn_energy;
    CHECK(after + system.lost_energy() == Catch::Approx(before).epsilon(1e-12));
    CHECK(system.lost_energy() == report.lost_energy);
}
