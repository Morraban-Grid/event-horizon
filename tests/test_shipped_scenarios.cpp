// Validation of the scenario files shipped in scenarios/ (spec 001: R10, A3, A4).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <string>

#include "io/scenario.hpp"
#include "physics/diagnostics.hpp"
#include "physics/integrators.hpp"

using Catch::Approx;

namespace {

std::filesystem::path scenario_path(const std::string& name) {
    return std::filesystem::path(EH_SCENARIOS_DIR) / (name + ".toml");
}

}  // namespace

TEST_CASE("Every shipped scenario parses", "[scenarios]") {
    std::size_t found = 0;
    for (const auto& entry : std::filesystem::directory_iterator(EH_SCENARIOS_DIR)) {
        if (entry.path().extension() != ".toml") continue;
        INFO("file: " << entry.path());
        CHECK_NOTHROW(eh::load_scenario(entry.path()));
        ++found;
    }
    CHECK(found >= 3);
}

TEST_CASE("R10: the three built-in scenarios exist", "[scenarios]") {
    for (const char* name : {"two-body-circular", "figure-eight", "random-cluster"}) {
        INFO(name);
        CHECK(std::filesystem::exists(scenario_path(name)));
    }
}

TEST_CASE("A3: the figure-eight stays periodic over 100 periods", "[scenarios][A3]") {
    eh::Scenario s = eh::load_scenario(scenario_path("figure-eight"));
    REQUIRE(s.bodies.size() == 3);

    constexpr double kPeriod = 6.32591398;
    constexpr int kStepsPerPeriod = 4000;
    constexpr int kPeriods = 100;
    const double dt = kPeriod / kStepsPerPeriod;

    const eh::Bodies initial = s.bodies;
    eh::Accelerations acc;
    eh::compute_accelerations(s.bodies, s.gravity, acc);
    eh::VelocityVerlet integrator;

    double worst = 0.0;
    for (int period = 1; period <= kPeriods; ++period) {
        for (int i = 0; i < kStepsPerPeriod; ++i) integrator.step(s.bodies, acc, s.gravity, dt);
        double error = 0.0;
        for (std::size_t b = 0; b < 3; ++b) {
            error = std::max(error, eh::norm(s.bodies.position(b) - initial.position(b)));
        }
        worst = std::max(worst, error);
    }

    INFO("worst position error over 100 periods: " << worst);
    CHECK(worst < 1e-3);
}

TEST_CASE("A4: figure-eight conserves momentum and angular momentum", "[scenarios][A4]") {
    eh::Scenario s = eh::load_scenario(scenario_path("figure-eight"));
    eh::Accelerations acc;
    eh::compute_accelerations(s.bodies, s.gravity, acc);

    const auto start = eh::compute_diagnostics(s.bodies, s.gravity);
    eh::VelocityVerlet integrator;
    for (int i = 0; i < 100000; ++i) integrator.step(s.bodies, acc, s.gravity, s.dt);
    const auto end = eh::compute_diagnostics(s.bodies, s.gravity);

    double momentum_scale = 0.0;
    for (std::size_t i = 0; i < 3; ++i) {
        momentum_scale += s.bodies.mass(i) * eh::norm(s.bodies.velocity(i));
    }
    CHECK(eh::norm(end.momentum) < 1e-10 * momentum_scale);
    CHECK(eh::norm(end.angular_momentum - start.angular_momentum) <
          1e-10 * eh::norm(start.angular_momentum) + 1e-12);
}

TEST_CASE("A4: random cluster conserves momentum and angular momentum", "[scenarios][A4]") {
    eh::Scenario s = eh::load_scenario(scenario_path("random-cluster"));
    eh::Accelerations acc;
    eh::compute_accelerations(s.bodies, s.gravity, acc);

    const auto start = eh::compute_diagnostics(s.bodies, s.gravity);
    eh::VelocityVerlet integrator;
    for (std::size_t i = 0; i < s.steps; ++i) integrator.step(s.bodies, acc, s.gravity, s.dt);
    const auto end = eh::compute_diagnostics(s.bodies, s.gravity);

    double momentum_scale = 0.0;
    for (std::size_t i = 0; i < s.bodies.size(); ++i) {
        momentum_scale += s.bodies.mass(i) * eh::norm(s.bodies.velocity(i));
    }
    CHECK(eh::norm(end.momentum) < 1e-10 * momentum_scale);
    CHECK(eh::norm(end.angular_momentum - start.angular_momentum) <
          1e-10 * eh::norm(start.angular_momentum));
}
