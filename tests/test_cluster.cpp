#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "core/error.hpp"
#include "io/cluster.hpp"
#include "physics/diagnostics.hpp"

using Catch::Approx;
using eh::ClusterOptions;

TEST_CASE("The same seed gives the same cluster", "[cluster]") {
    ClusterOptions o;
    o.bodies = 50;
    o.seed = 99;
    const auto a = eh::make_random_cluster(o);
    const auto b = eh::make_random_cluster(o);
    CHECK(eh::to_toml(a) == eh::to_toml(b));

    o.seed = 100;
    CHECK(eh::to_toml(a) != eh::to_toml(eh::make_random_cluster(o)));
}

TEST_CASE("Cluster is in the centre-of-mass frame with unit total mass", "[cluster]") {
    ClusterOptions o;
    o.bodies = 300;
    o.seed = 7;
    const auto s = eh::make_random_cluster(o);

    REQUIRE(s.bodies.size() == 300);
    double mass = 0.0;
    eh::Vec3 com;
    for (std::size_t i = 0; i < s.bodies.size(); ++i) {
        mass += s.bodies.mass(i);
        com += s.bodies.mass(i) * s.bodies.position(i);
    }
    CHECK(mass == Approx(1.0));
    CHECK(eh::norm(com) < 1e-12);
    CHECK(eh::norm(eh::compute_diagnostics(s.bodies, s.gravity).momentum) < 1e-12);
}

TEST_CASE("Cluster is roughly virialized and bound", "[cluster]") {
    ClusterOptions o;
    o.bodies = 2000;
    o.seed = 3;
    o.softening = 0.0;
    const auto s = eh::make_random_cluster(o);
    const auto d = eh::compute_diagnostics(s.bodies, s.gravity);

    CHECK(d.total_energy < 0.0);
    const double virial_ratio = 2.0 * d.kinetic_energy / std::abs(d.potential_energy);
    CHECK(virial_ratio == Approx(1.0).margin(0.15));
}

TEST_CASE("to_toml output parses back to the same scenario", "[cluster]") {
    ClusterOptions o;
    o.bodies = 20;
    o.seed = 5;
    o.dt = 0.0025;
    o.steps = 400;
    o.softening = 0.1;
    const auto original = eh::make_random_cluster(o);
    const auto parsed = eh::parse_scenario(eh::to_toml(original));

    CHECK(parsed.name == original.name);
    CHECK(parsed.dt == original.dt);
    CHECK(parsed.steps == original.steps);
    CHECK(parsed.output_interval == original.output_interval);
    CHECK(parsed.gravity.softening == original.gravity.softening);
    REQUIRE(parsed.bodies.size() == original.bodies.size());
    for (std::size_t i = 0; i < original.bodies.size(); ++i) {
        CHECK(parsed.bodies.mass(i) == original.bodies.mass(i));
        CHECK(parsed.bodies.position(i) == original.bodies.position(i));
        CHECK(parsed.bodies.velocity(i) == original.bodies.velocity(i));
    }
}

TEST_CASE("Invalid cluster options are rejected", "[cluster][validation]") {
    ClusterOptions o;
    o.bodies = 1;
    CHECK_THROWS_AS(eh::make_random_cluster(o), eh::ValidationError);
    o = {};
    o.dt = 0.0;
    CHECK_THROWS_AS(eh::make_random_cluster(o), eh::ValidationError);
    o = {};
    o.steps = 0;
    CHECK_THROWS_AS(eh::make_random_cluster(o), eh::ValidationError);
    o = {};
    o.softening = -1.0;
    CHECK_THROWS_AS(eh::make_random_cluster(o), eh::ValidationError);
}
