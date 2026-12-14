// Spec 003, milestone 1: body kinds and the post-Newtonian scenario keys (R1, R4, R7, R8, A9, A14).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <string>
#include <vector>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "io/cluster.hpp"
#include "io/scenario.hpp"
#include "physics/collisions.hpp"
#include "sim/simulation.hpp"

using Catch::Matchers::ContainsSubstring;
using eh::BodyKind;
using eh::ValidationError;

namespace {

std::string scenario_text(const std::string& sim, const std::string& bodies) {
    return "[simulation]\n" + sim + "\n" + bodies;
}

const char* kTwoBodies = R"(
[[body]]
mass = 1000.0
position = [0, 0, 0]
[[body]]
mass = 1.0
position = [10, 0, 0]
velocity = [0, 10, 0]
)";

const char* kPnSim = "integrator = \"pn_verlet\"\nspeed_of_light = 100.0\ndt = 0.01\nsteps = 10";

}  // namespace

TEST_CASE("Bodies keep their kind through compaction and reject bad kinds", "[bodies][kind]") {
    eh::Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(2.0, {1, 0, 0}, {}, 0.5, BodyKind::BlackHole);
    b.add(3.0, {2, 0, 0}, {});
    b.add(4.0, {3, 0, 0}, {}, 0.1, BodyKind::BlackHole);
    CHECK(b.kind(0) == BodyKind::Ordinary);
    CHECK(b.is_black_hole(1));

    b.remove_flagged({1, 0, 0, 0});
    REQUIRE(b.size() == 3);
    CHECK(b.is_black_hole(0));  // the former body 1
    CHECK_FALSE(b.is_black_hole(1));
    CHECK(b.is_black_hole(2));

    // A black hole needs a positive mass.
    eh::Bodies bad;
    CHECK_THROWS_AS(bad.add(0.0, {}, {}, 0.0, BodyKind::BlackHole), ValidationError);
    CHECK(bad.size() == 0);
    bad.add(1.0, {}, {});
    bad.set_kind(0, static_cast<BodyKind>(7));
    CHECK_THROWS_AS(bad.validate(), ValidationError);
}

TEST_CASE("A merge with a black hole keeps the black-hole kind", "[bodies][kind][collisions]") {
    eh::Bodies b;
    b.add(1.0, {0, 0, 0}, {}, 1.0);                       // a star, heavier ...
    b.add(0.5, {0.5, 0, 0}, {}, 1.0, BodyKind::BlackHole);  // ... than the black hole
    eh::GravityParams g;
    g.threads = 1;
    eh::CollisionSystem system(eh::CollisionMethod::Direct, g);
    CHECK(system.resolve(b).merges == 1);
    REQUIRE(b.size() == 1);
    CHECK(b.is_black_hole(0));
}

TEST_CASE("speed_of_light and black_hole parse; the horizon radius is derived", "[scenario][pn]") {
    const eh::Scenario s = eh::parse_scenario(scenario_text(
        std::string(kPnSim) + "\nG = 2.0",
        "[[body]]\nmass = 50.0\nposition = [0,0,0]\nblack_hole = true\n"
        "[[body]]\nmass = 1.0\nposition = [10,0,0]\nradius = 0.5\n"));
    REQUIRE(s.speed_of_light.has_value());
    CHECK(*s.speed_of_light == 100.0);
    CHECK(s.integrator == eh::IntegratorKind::PnVerlet);
    CHECK(s.bodies.is_black_hole(0));
    CHECK_FALSE(s.bodies.is_black_hole(1));
    // A9: r_s = 2 G M / c^2 = 2 * 2 * 50 / 1e4, to the last bit.
    CHECK(s.bodies.radius(0) == 2.0 * 2.0 * 50.0 / (100.0 * 100.0));
    CHECK(s.bodies.radius(1) == 0.5);

    const eh::Scenario newtonian = eh::parse_scenario(scenario_text(
        "integrator = \"velocity_verlet\"\ndt = 0.01\nsteps = 10", kTwoBodies));
    CHECK_FALSE(newtonian.speed_of_light.has_value());
}

TEST_CASE("A14: invalid post-Newtonian combinations name the keys", "[scenario][pn][validation][A14]") {
    struct Case {
        std::string sim;
        std::string bodies;
        std::vector<std::string> expected;
    };
    const std::string two = kTwoBodies;
    const Case cases[] = {
        {"integrator = \"velocity_verlet\"\nspeed_of_light = 100\ndt = 0.01\nsteps = 10", two,
         {"simulation.speed_of_light", "pn_verlet", "velocity_verlet"}},
        {"integrator = \"yoshida4\"\nspeed_of_light = 100\ndt = 0.01\nsteps = 10", two,
         {"simulation.speed_of_light", "yoshida4"}},
        {"integrator = \"hermite4\"\nspeed_of_light = 100\ndt = 0.01\nsteps = 10", two,
         {"speed_of_light", "hermite4"}},
        {"integrator = \"pn_verlet\"\nforce = \"barnes_hut\"\nspeed_of_light = 100\ndt = 0.01\nsteps = 10", two,
         {"simulation.speed_of_light", "direct", "barnes_hut"}},
        {"integrator = \"pn_verlet\"\ndt = 0.01\nsteps = 10", two, {"simulation.integrator", "pn_verlet", "speed_of_light"}},
        {"integrator = \"pn_verlet\"\nspeed_of_light = 0\ndt = 0.01\nsteps = 10", two, {"simulation.speed_of_light", "positive"}},
        {"integrator = \"pn_verlet\"\nspeed_of_light = -3\ndt = 0.01\nsteps = 10", two, {"simulation.speed_of_light", "positive"}},
        {"integrator = \"pn_verlet\"\nspeed_of_light = \"fast\"\ndt = 0.01\nsteps = 10", two, {"simulation.speed_of_light", "number"}},
        {"integrator = \"velocity_verlet\"\ndt = 0.01\nsteps = 10",
         "[[body]]\nmass = 5.0\nposition = [0,0,0]\nblack_hole = true\n",
         {"body[0].black_hole", "speed_of_light"}},
        {kPnSim, "[[body]]\nmass = 5.0\nposition = [0,0,0]\nblack_hole = true\nradius = 1.0\n",
         {"body[0].radius", "black hole"}},
        {kPnSim, "[[body]]\nmass = 0.0\nposition = [0,0,0]\nblack_hole = true\n",
         {"body[0].mass", "positive"}},
        {kPnSim, "[[body]]\nmass = 1.0\nposition = [0,0,0]\nblack_hole = 1\n",
         {"body[0].black_hole", "true or false"}},
        {"integrator = \"pn_verlet\"\ntime_step = \"adaptive\"\nspeed_of_light = 100\ndt = 0.1\nend_time = 5", two,
         {"simulation.time_step", "hermite4"}},
    };
    for (const auto& c : cases) {
        INFO("simulation:\n" << c.sim << "\nbodies:\n" << c.bodies);
        try {
            eh::parse_scenario(scenario_text(c.sim, c.bodies), "t.toml");
            FAIL("expected a ValidationError");
        } catch (const ValidationError& e) {
            for (const auto& piece : c.expected) CHECK_THAT(e.what(), ContainsSubstring(piece));
        }
    }
}

TEST_CASE("to_toml writes the post-Newtonian keys and reads back", "[scenario][pn]") {
    eh::Scenario s = eh::parse_scenario(scenario_text(
        kPnSim, "[[body]]\nmass = 50.0\nposition = [0,0,0]\nblack_hole = true\n"
                "[[body]]\nmass = 1.0\nposition = [10,0,0]\nvelocity = [0, 3, 0]\n"));
    const eh::Scenario back = eh::parse_scenario(eh::to_toml(s));
    REQUIRE(back.speed_of_light.has_value());
    CHECK(*back.speed_of_light == *s.speed_of_light);
    CHECK(back.integrator == eh::IntegratorKind::PnVerlet);
    CHECK(back.bodies.is_black_hole(0));
    CHECK(back.bodies.radius(0) == s.bodies.radius(0));
    CHECK_FALSE(back.bodies.is_black_hole(1));
}

TEST_CASE("The driver reports that pn_verlet is not implemented yet", "[scenario][pn]") {
    // Placeholder until milestone 3 (spec 003 T11); this test is replaced there.
    eh::Scenario s = eh::parse_scenario(scenario_text(kPnSim, kTwoBodies));
    CHECK_THROWS_AS(eh::run_simulation(std::move(s), {}), eh::Error);
}
