// Scenario keys and the extended driver (spec 002 R5, R7-R9, R16-R18; A11, A17).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "io/scenario.hpp"
#include "orbit_helpers.hpp"
#include "random_helpers.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"

using Catch::Approx;
using Catch::Matchers::ContainsSubstring;
using eh::RunOptions;
using eh::Scenario;
using eh::ValidationError;

namespace {

const char* kBodies = R"(
[[body]]
mass = 1.0
position = [0, 0, 0]
[[body]]
mass = 0.001
position = [1, 0, 0]
velocity = [0, 1, 0]
radius = 0.01
)";

std::string scenario_text(const std::string& simulation_keys) {
    return "[simulation]\n" + simulation_keys + "\n" + kBodies;
}

std::vector<std::string> lines_of(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

/// Column `index` (0-based) of a CSV row, as a number.
double column(const std::string& row, int index) {
    std::istringstream in(row);
    std::string cell;
    for (int i = 0; i <= index; ++i) std::getline(in, cell, ',');
    return std::stod(cell);
}

}  // namespace

TEST_CASE("New scenario keys parse and have the documented defaults", "[scenario][driver]") {
    const Scenario defaults =
        eh::parse_scenario(scenario_text("integrator = \"velocity_verlet\"\ndt = 0.01\nsteps = 10"));
    CHECK(defaults.force == eh::ForceKind::Direct);
    CHECK(defaults.time_step == eh::TimeStepMode::Fixed);
    CHECK(defaults.diagnostics_interval == 1);
    CHECK_FALSE(defaults.collisions);
    CHECK(defaults.theta == 0.5);
    CHECK(defaults.bodies.radius(0) == 0.0);
    CHECK(defaults.bodies.radius(1) == 0.01);

    const Scenario tree = eh::parse_scenario(scenario_text(
        "integrator = \"yoshida4\"\nforce = \"barnes_hut\"\ntheta = 0.3\ndt = 0.01\nsteps = 10\n"
        "diagnostics_interval = 5\ncollisions = true"));
    CHECK(tree.integrator == eh::IntegratorKind::Yoshida4);
    CHECK(tree.force == eh::ForceKind::BarnesHut);
    CHECK(tree.theta == 0.3);
    CHECK(tree.diagnostics_interval == 5);
    CHECK(tree.collisions);

    const Scenario adaptive = eh::parse_scenario(scenario_text(
        "integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1\neta = 0.01\n"
        "end_time = 50\noutput_time_interval = 5"));
    CHECK(adaptive.time_step == eh::TimeStepMode::Adaptive);
    CHECK(adaptive.eta == 0.01);
    CHECK(adaptive.end_time == 50.0);
    CHECK(adaptive.output_time_interval == 5.0);

    const Scenario no_interval = eh::parse_scenario(scenario_text(
        "integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1\nend_time = 50"));
    CHECK(no_interval.eta == 0.02);
    CHECK(no_interval.output_time_interval == 50.0);  // default: only the first and last frame
}

TEST_CASE("A11: incompatible combinations are rejected naming the keys", "[scenario][validation][A11]") {
    struct Case {
        std::string keys;
        std::vector<std::string> expected;  // every substring must appear
    };
    const Case cases[] = {
        // hermite4 + barnes_hut names both
        {"integrator = \"hermite4\"\nforce = \"barnes_hut\"\ndt = 0.1\nsteps = 5",
         {"hermite4", "barnes_hut", "simulation.integrator"}},
        {"integrator = \"hermite4\"\nforce = \"barnes_hut\"\ntime_step = \"adaptive\"\ndt = 0.1\nend_time = 5",
         {"hermite4", "barnes_hut"}},
        // adaptive needs hermite4
        {"integrator = \"yoshida4\"\ntime_step = \"adaptive\"\ndt = 0.1\nend_time = 5",
         {"simulation.time_step", "hermite4"}},
        // steps together with adaptive
        {"integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1\nsteps = 5\nend_time = 5",
         {"simulation.steps", "fixed"}},
        {"integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1",
         {"missing required key 'end_time'"}},
        // adaptive-only keys in fixed mode
        {"integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5\nend_time = 5", {"simulation.end_time", "adaptive"}},
        {"integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5\neta = 0.1", {"simulation.eta", "adaptive"}},
        {"integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5\noutput_time_interval = 1", {"output_time_interval"}},
        // theta
        {"integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5\ntheta = 0.5", {"simulation.theta", "barnes_hut"}},
        {"integrator = \"leapfrog\"\nforce = \"barnes_hut\"\ntheta = 0.0\ndt = 0.1\nsteps = 5", {"theta", "(0, 2]"}},
        {"integrator = \"leapfrog\"\nforce = \"barnes_hut\"\ntheta = 2.5\ndt = 0.1\nsteps = 5", {"theta", "(0, 2]"}},
        // bad values
        {"integrator = \"leapfrog\"\nforce = \"fmm\"\ndt = 0.1\nsteps = 5", {"unknown force 'fmm'", "barnes_hut"}},
        {"integrator = \"leapfrog\"\ntime_step = \"lazy\"\ndt = 0.1\nsteps = 5", {"unknown time_step 'lazy'"}},
        {"integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1\nend_time = -1", {"simulation.end_time", "positive"}},
        {"integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1\nend_time = 5\neta = 0", {"simulation.eta", "positive"}},
        {"integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 0.1\nend_time = 5\noutput_time_interval = 0", {"output_time_interval"}},
        {"integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5\ndiagnostics_interval = 0", {"simulation.diagnostics_interval", "positive"}},
        {"integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5\ncollisions = \"yes\"", {"simulation.collisions", "true or false"}},
    };
    for (const auto& c : cases) {
        INFO("keys:\n" << c.keys);
        try {
            eh::parse_scenario(scenario_text(c.keys), "t.toml");
            FAIL("expected a ValidationError");
        } catch (const ValidationError& e) {
            for (const auto& piece : c.expected) CHECK_THAT(e.what(), ContainsSubstring(piece));
        }
    }

    CHECK_THROWS_AS(eh::parse_scenario(scenario_text("integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5").replace(
                        scenario_text("integrator = \"leapfrog\"\ndt = 0.1\nsteps = 5").find("radius = 0.01"), 13,
                        "radius = -1.0"),
                    "t.toml"),
                    ValidationError);
}

TEST_CASE("The library API rejects hermite4 with barnes_hut too", "[driver][A11]") {
    Scenario s = eh::parse_scenario(scenario_text("integrator = \"hermite4\"\ndt = 0.1\nsteps = 3"));
    s.force = eh::ForceKind::BarnesHut;
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.file("o");
    CHECK_THROWS_WITH(eh::run_simulation(s, options), ContainsSubstring("hermite4"));
    s.force = eh::ForceKind::Direct;
    s.integrator = eh::IntegratorKind::Yoshida4;
    s.time_step = eh::TimeStepMode::Adaptive;
    CHECK_THROWS_AS(eh::run_simulation(s, options), ValidationError);
}

TEST_CASE("Every integrator and force combination runs end to end", "[driver]") {
    eh::testing::TempDir dir;
    struct Combo {
        const char* integrator;
        const char* force;
    };
    for (const Combo c : {Combo{"leapfrog", "direct"}, Combo{"velocity_verlet", "barnes_hut"},
                          Combo{"yoshida4", "direct"}, Combo{"yoshida4", "barnes_hut"},
                          Combo{"hermite4", "direct"}}) {
        INFO(c.integrator << " + " << c.force);
        Scenario s = eh::parse_scenario(scenario_text(
            std::string("integrator = \"") + c.integrator + "\"\nforce = \"" + c.force +
            "\"\ndt = 0.005\nsteps = 200\noutput_interval = 100"));
        RunOptions options;
        options.output_dir = dir.file(std::string(c.integrator) + c.force);
        const auto r = eh::run_simulation(s, options);
        CHECK(r.steps_taken == 200);
        CHECK(r.snapshots_written == 3);
        CHECK(r.max_energy_drift < 1e-4);
    }
}

TEST_CASE("R18: diagnostics_interval thins the diagnostics file", "[driver]") {
    eh::testing::TempDir dir;
    Scenario s = eh::parse_scenario(scenario_text(
        "integrator = \"velocity_verlet\"\ndt = 0.01\nsteps = 100\noutput_interval = 30\ndiagnostics_interval = 20"));
    RunOptions options;
    options.output_dir = dir.file("o");
    eh::run_simulation(s, options);

    const auto rows = lines_of(options.output_dir / "diagnostics.csv");
    // header, step 0, then multiples of 20 and of 30 (snapshots), and the last step.
    std::vector<int> steps;
    for (std::size_t i = 1; i < rows.size(); ++i) steps.push_back(static_cast<int>(column(rows[i], 0)));
    CHECK(steps == std::vector<int>{0, 20, 30, 40, 60, 80, 90, 100});
    CHECK_THAT(rows[0], ContainsSubstring("lost_energy,bodies"));
}

TEST_CASE("A9/A10: an adaptive run ends exactly at end_time with snapshots on schedule", "[driver][A10]") {
    eh::testing::TempDir dir;
    // Eccentric orbit, e = 0.7, sun and planet.
    eh::testing::TwoBodyEccentric sys(1.0, 1e-3, 1.0, 0.7);
    Scenario s;
    s.bodies = sys.bodies;
    s.integrator = eh::IntegratorKind::Hermite4;
    s.time_step = eh::TimeStepMode::Adaptive;
    s.dt = sys.period / 20.0;
    s.eta = 0.01;
    s.end_time = 3.3 * sys.period;
    s.output_time_interval = sys.period;

    RunOptions options;
    options.output_dir = dir.file("o");
    options.write_csv = false;
    const auto r = eh::run_simulation(s, options);

    CHECK(r.final_time == s.end_time);
    CHECK(r.snapshots_written == 5);  // 0, 1, 2, 3 periods and the end
    CHECK(r.max_energy_drift < 5e-5);  // measured 6.0e-6

    eh::BinarySnapshotReader reader(options.output_dir / "snapshots.ehs");
    eh::SnapshotFrame f;
    std::vector<double> times;
    while (reader.read_next(f)) times.push_back(f.time);
    REQUIRE(times.size() == 5);
    for (int k = 0; k < 4; ++k) CHECK(times[k] == k * sys.period);
    CHECK(times[4] == s.end_time);
}

TEST_CASE("R16: a collision run keeps E + lost_energy and shrinks the body count", "[driver][collisions]") {
    for (auto force : {eh::ForceKind::Direct, eh::ForceKind::BarnesHut}) {
        INFO("force " << eh::to_string(force));
        eh::testing::TempDir dir;
        Scenario s;
        s.bodies = eh::testing::make_cluster(150, 14);
        for (auto& r : s.bodies.radii()) r = 0.15;
        s.integrator = eh::IntegratorKind::Yoshida4;
        s.force = force;
        s.dt = 0.002;
        s.steps = 150;
        s.output_interval = 50;
        s.collisions = true;
        s.gravity.softening = 0.05;

        RunOptions options;
        options.output_dir = dir.file("o");
        const auto r = eh::run_simulation(s, options);

        CHECK(r.merges > 0);
        CHECK(r.final_bodies.size() == 150 - r.merges);
        CHECK(r.lost_energy != 0.0);  // negative here: collapsing bodies to points raises the potential
        INFO("max drift of E + lost_energy: " << r.max_energy_drift << ", lost " << r.lost_energy);
        // Measured: 3.0e-11 (direct, exact ledger) and 4.7e-6 (Barnes-Hut, approximate forces).
        CHECK(r.max_energy_drift < (force == eh::ForceKind::Direct ? 1e-9 : 1e-4));
        // Variable body counts end up in the binary file and in the diagnostics column.
        eh::BinarySnapshotReader reader(options.output_dir / "snapshots.ehs");
        eh::SnapshotFrame first, last, f;
        REQUIRE(reader.read_next(first));
        while (reader.read_next(f)) last = f;
        CHECK(first.bodies.size() == 150);
        CHECK(last.bodies.size() == r.final_bodies.size());
        const auto rows = lines_of(options.output_dir / "diagnostics.csv");
        CHECK(column(rows.back(), 13) == static_cast<double>(r.final_bodies.size()));
        CHECK(column(rows.back(), 12) == Approx(r.lost_energy).epsilon(1e-14));
    }
}

TEST_CASE("A15 (small): collision runs are bitwise identical for any thread count", "[driver][collisions][N1]") {
    auto run = [](int threads) {
        Scenario s;
        s.bodies = eh::testing::make_cluster(200, 4);
        for (auto& r : s.bodies.radii()) r = 0.12;
        s.integrator = eh::IntegratorKind::VelocityVerlet;
        s.dt = 0.002;
        s.steps = 100;
        s.output_interval = 100;
        s.collisions = true;
        s.gravity.softening = 0.05;
        s.gravity.threads = threads;
        eh::testing::TempDir dir;
        RunOptions options;
        options.output_dir = dir.file("o");
        options.write_csv = false;
        options.write_binary = false;
        return eh::run_simulation(s, options);
    };
    const auto ref = run(1);
    REQUIRE(ref.merges > 0);
    for (int threads : {2, 4}) {
        const auto r = run(threads);
        REQUIRE(r.final_bodies.size() == ref.final_bodies.size());
        CHECK(std::memcmp(r.final_bodies.px().data(), ref.final_bodies.px().data(),
                          r.final_bodies.size() * sizeof(double)) == 0);
        CHECK(std::memcmp(r.final_bodies.vz().data(), ref.final_bodies.vz().data(),
                          r.final_bodies.size() * sizeof(double)) == 0);
        CHECK(r.final_bodies.ids() == ref.final_bodies.ids());
        CHECK(std::memcmp(&r.lost_energy, &ref.lost_energy, sizeof(double)) == 0);
    }
}

TEST_CASE("Spec 001 behaviour is unchanged for old scenarios", "[driver][A18]") {
    // A scenario written for v0.1 (no new keys) still parses and runs the same way.
    Scenario s = eh::parse_scenario(R"(
[simulation]
integrator = "velocity_verlet"
dt = 0.01
steps = 50
[[body]]
mass = 1.0
position = [0, 0, 0]
[[body]]
mass = 1.0
position = [1, 0, 0]
velocity = [0, 0.7, 0]
)");
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.file("o");
    eh::run_simulation(s, options);
    CHECK(lines_of(options.output_dir / "diagnostics.csv").size() == 1 + 51);  // a row per step
}

TEST_CASE("R18: large systems with per-step diagnostics get a warning", "[driver][R18]") {
    Scenario s;
    s.bodies = eh::testing::make_cluster(eh::kLargeDiagnosticsBodies + 1, 1);
    s.diagnostics_interval = 1;
    CHECK_THAT(eh::diagnostics_cost_warning(s), ContainsSubstring("diagnostics_interval"));
    s.diagnostics_interval = 10;
    CHECK(eh::diagnostics_cost_warning(s).empty());

    s.diagnostics_interval = 1;
    s.bodies = eh::testing::make_cluster(eh::kLargeDiagnosticsBodies, 1);  // exactly the limit: fine
    CHECK(eh::diagnostics_cost_warning(s).empty());
}
