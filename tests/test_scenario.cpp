#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <fstream>
#include <string>

#include "core/error.hpp"
#include "io/scenario.hpp"
#include "temp_dir.hpp"

using Catch::Matchers::ContainsSubstring;
using eh::IntegratorKind;
using eh::ValidationError;
using eh::Vec3;

namespace {

const std::string kValid = R"(
name = "two-body"

[simulation]
integrator = "leapfrog"
dt = 0.01
steps = 500
output_interval = 10
softening = 0.05
G = 2.0
threads = 4

[[body]]
mass = 5.0
position = [0.0, 0.0, 0.0]

[[body]]
mass = 1
position = [1, 0, 0]
velocity = [0, 1.5, 0]
)";

/// Replaces the first occurrence of `from` in the valid scenario.
std::string valid_with(const std::string& from, const std::string& to) {
    std::string s = kValid;
    const auto pos = s.find(from);
    REQUIRE(pos != std::string::npos);
    s.replace(pos, from.size(), to);
    return s;
}

}  // namespace

TEST_CASE("A complete scenario is parsed", "[scenario]") {
    const auto s = eh::parse_scenario(kValid);

    CHECK(s.name == "two-body");
    CHECK(s.integrator == IntegratorKind::Leapfrog);
    CHECK(s.dt == 0.01);
    CHECK(s.steps == 500);
    CHECK(s.output_interval == 10);
    CHECK(s.gravity.softening == 0.05);
    CHECK(s.gravity.G == 2.0);
    CHECK(s.gravity.threads == 4);

    REQUIRE(s.bodies.size() == 2);
    CHECK(s.bodies.mass(0) == 5.0);
    CHECK(s.bodies.velocity(0) == Vec3{0, 0, 0});  // default: at rest
    CHECK(s.bodies.mass(1) == 1.0);                 // integer accepted as number
    CHECK(s.bodies.position(1) == Vec3{1, 0, 0});
    CHECK(s.bodies.velocity(1) == Vec3{0, 1.5, 0});
}

TEST_CASE("Optional keys take their defaults", "[scenario]") {
    const auto s = eh::parse_scenario(R"(
[simulation]
integrator = "velocity_verlet"
dt = 0.1
steps = 10

[[body]]
mass = 1.0
position = [0, 0, 0]
)");
    CHECK(s.name.empty());
    CHECK(s.integrator == IntegratorKind::VelocityVerlet);
    CHECK(s.output_interval == 1);
    CHECK(s.gravity.softening == 0.0);
    CHECK(s.gravity.G == 1.0);
    CHECK(s.gravity.threads == 0);
}

TEST_CASE("Invalid scenarios are rejected with a clear message", "[scenario][validation]") {
    struct Case {
        std::string text;
        std::string expected_in_message;
    };
    const Case cases[] = {
        {"this is = not [valid toml", "line"},
        {valid_with("dt = 0.01\n", ""), "missing required key 'dt'"},
        {valid_with("dt = 0.01", "dt = 0.0"), "simulation.dt: must be positive"},
        {valid_with("dt = 0.01", "dt = -1.0"), "simulation.dt: must be positive"},
        {valid_with("dt = 0.01", "dt = \"fast\""), "simulation.dt: must be a number"},
        {valid_with("dt = 0.01", "dt = nan"), "must be finite"},
        {valid_with("steps = 500", "steps = 0"), "simulation.steps: must be positive"},
        {valid_with("steps = 500", "steps = 1.5"), "simulation.steps: must be an integer"},
        {valid_with("\"leapfrog\"", "\"rk4\""), "unknown integrator 'rk4'"},
        {valid_with("output_interval = 10", "output_interval = 0"), "output_interval: must be positive"},
        {valid_with("softening = 0.05", "softening = -1.0"), "softening: must not be negative"},
        {valid_with("G = 2.0", "G = 0.0"), "simulation.G: must be positive"},
        {valid_with("threads = 4", "threads = -1"), "simulation.threads"},
        {valid_with("dt = 0.01", "dt = 0.01\ndtt = 3"), "unknown key 'dtt'"},
        {valid_with("mass = 5.0", "mass = -5.0"), "body[0]"},
        {valid_with("mass = 5.0", "mass = 5.0\ncolour = \"red\""), "unknown key 'colour'"},
        {valid_with("position = [1, 0, 0]", "position = [1, 0]"), "body[1].position"},
        {valid_with("position = [1, 0, 0]", "position = [1, 0, \"x\"]"), "body[1].position"},
        {valid_with("position = [1, 0, 0]", "position = [1, 0, inf]"), "finite"},
    };

    for (const auto& c : cases) {
        INFO("scenario:\n" << c.text);
        CHECK_THROWS_AS(eh::parse_scenario(c.text, "test.toml"), ValidationError);
        try {
            eh::parse_scenario(c.text, "test.toml");
        } catch (const ValidationError& e) {
            CHECK_THAT(e.what(), ContainsSubstring("test.toml"));
            CHECK_THAT(e.what(), ContainsSubstring(c.expected_in_message));
        }
    }
}

TEST_CASE("Missing sections are rejected", "[scenario][validation]") {
    CHECK_THROWS_AS(eh::parse_scenario("name = \"x\""), ValidationError);

    CHECK_THROWS_AS(eh::parse_scenario(R"(
[simulation]
integrator = "leapfrog"
dt = 0.1
steps = 1
)"),
                    ValidationError);  // no bodies

    CHECK_THROWS_AS(eh::parse_scenario("extra = 1\n" + kValid), ValidationError);
}

TEST_CASE("Scenario files are loaded from disk", "[scenario][io]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("s.toml");
    {
        std::ofstream out(path);
        out << kValid;
    }
    const auto s = eh::load_scenario(path);
    CHECK(s.bodies.size() == 2);

    CHECK_THROWS_AS(eh::load_scenario(dir.file("missing.toml")), eh::IoError);
}

TEST_CASE("Integrator names round-trip", "[scenario]") {
    CHECK(eh::to_string(IntegratorKind::Leapfrog) == "leapfrog");
    CHECK(eh::to_string(IntegratorKind::VelocityVerlet) == "velocity_verlet");
}
