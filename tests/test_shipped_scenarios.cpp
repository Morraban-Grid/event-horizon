// Validation of the scenario files shipped in scenarios/ (spec 001: R10, A3, A4).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <string>

#include <cstring>

#include "io/scenario.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"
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
    CHECK(found >= 6);
}

TEST_CASE("R10: the three built-in scenarios exist", "[scenarios]") {
    for (const char* name : {"two-body-circular", "figure-eight", "random-cluster", "plummer-10k",
                             "eccentric-kepler", "cold-collapse"}) {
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

TEST_CASE("R20: plummer-10k is a Barnes-Hut scenario of 10,000 bodies", "[scenarios][R20]") {
    const eh::Scenario s = eh::load_scenario(scenario_path("plummer-10k"));
    CHECK(s.bodies.size() == 10000);
    CHECK(s.force == eh::ForceKind::BarnesHut);
    CHECK(s.diagnostics_interval > 1);  // otherwise every step pays an O(N^2) potential
    CHECK(eh::diagnostics_cost_warning(s).empty());
}

TEST_CASE("R20: eccentric-kepler runs adaptively and ends exactly at end_time", "[scenarios][R20]") {
    eh::Scenario s = eh::load_scenario(scenario_path("eccentric-kepler"));
    CHECK(s.integrator == eh::IntegratorKind::Hermite4);
    CHECK(s.time_step == eh::TimeStepMode::Adaptive);

    eh::testing::TempDir dir;
    eh::RunOptions options;
    options.output_dir = dir.file("o");
    options.write_csv = false;
    options.write_binary = false;
    const double end_time = s.end_time;
    const auto r = eh::run_simulation(std::move(s), options);
    CHECK(r.final_time == end_time);
    CHECK(r.snapshots_written == 21);        // 0 and one per orbit, 20 orbits
    CHECK(r.max_energy_drift < 1e-4);        // measured 1.7e-5 in 6,809 steps
}

TEST_CASE("A15: cold-collapse is bitwise identical for 1, 2 and 4 threads", "[scenarios][A15][N1]") {
    // Run through the collapse (free-fall time about 1.1) and beyond, with a step four
    // times coarser than the scenario's so the sanitizer jobs stay fast.
    auto run = [](int threads) {
        eh::Scenario s = eh::load_scenario(scenario_path("cold-collapse"));
        s.dt *= 4.0;
        s.steps = 650;
        s.output_interval = 650;
        s.diagnostics_interval = 25;
        s.gravity.threads = threads;
        eh::testing::TempDir dir;
        eh::RunOptions options;
        options.output_dir = dir.file("o");
        options.write_csv = false;
        options.write_binary = false;
        return eh::run_simulation(std::move(s), options);
    };

    const auto reference = run(1);
    REQUIRE(reference.merges > 100);  // the scenario really collapses and merges
    // E + lost_energy is conserved between merges to the integrator's accuracy.
    CHECK(reference.max_energy_drift < 1e-3);  // [calibrate]
    WARN("A15 measured: " << reference.merges << " merges, drift " << reference.max_energy_drift);

    for (int threads : {2, 4}) {
        INFO("threads = " << threads);
        const auto r = run(threads);
        REQUIRE(r.final_bodies.size() == reference.final_bodies.size());
        const std::size_t bytes = r.final_bodies.size() * sizeof(double);
        CHECK(std::memcmp(r.final_bodies.px().data(), reference.final_bodies.px().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.py().data(), reference.final_bodies.py().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.pz().data(), reference.final_bodies.pz().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.vx().data(), reference.final_bodies.vx().data(), bytes) == 0);
        CHECK(std::memcmp(r.final_bodies.masses().data(), reference.final_bodies.masses().data(), bytes) == 0);
        CHECK(r.final_bodies.ids() == reference.final_bodies.ids());
        CHECK(r.merges == reference.merges);
        CHECK(std::memcmp(&r.lost_energy, &reference.lost_energy, sizeof(double)) == 0);
    }
}
