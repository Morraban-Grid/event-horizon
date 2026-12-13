// End-to-end tests of the simulation driver (spec 001: R5, R6, R10).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <string>
#include <vector>

#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "io/scenario.hpp"
#include "orbit_helpers.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"

using Catch::Approx;
using eh::RunOptions;
using eh::Scenario;

namespace {

Scenario two_body_scenario(std::size_t steps, std::size_t interval, eh::IntegratorKind kind) {
    eh::testing::TwoBodyCircular sys(1000.0, 1.0, 1.0);
    Scenario s;
    s.name = "test";
    s.bodies = sys.bodies;
    s.integrator = kind;
    s.dt = sys.period / 1000.0;
    s.steps = steps;
    s.output_interval = interval;
    return s;
}

std::size_t count_lines(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::size_t n = 0;
    for (std::string line; std::getline(in, line);) ++n;
    return n;
}

}  // namespace

TEST_CASE("A run writes diagnostics, CSV and binary snapshots", "[simulation]") {
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.file("run");

    const auto result =
        eh::run_simulation(two_body_scenario(100, 25, eh::IntegratorKind::VelocityVerlet), options);

    // Snapshots at steps 0, 25, 50, 75, 100.
    CHECK(result.snapshots_written == 5);
    CHECK(count_lines(options.output_dir / "diagnostics.csv") == 1 + 101);  // header + steps 0..100
    CHECK(count_lines(options.output_dir / "snapshots.csv") == 1 + 5 * 2);  // header + 5 frames x 2 bodies

    eh::BinarySnapshotReader reader(options.output_dir / "snapshots.ehs");
    eh::SnapshotFrame frame;
    std::vector<std::uint64_t> steps;
    while (reader.read_next(frame)) steps.push_back(frame.step);
    CHECK(steps == std::vector<std::uint64_t>{0, 25, 50, 75, 100});
}

TEST_CASE("The last step is always written even off the interval", "[simulation]") {
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.file("run");
    options.write_csv = false;

    const auto result =
        eh::run_simulation(two_body_scenario(70, 25, eh::IntegratorKind::Leapfrog), options);

    CHECK(result.snapshots_written == 4);  // 0, 25, 50, 70
    eh::BinarySnapshotReader reader(options.output_dir / "snapshots.ehs");
    eh::SnapshotFrame frame;
    std::uint64_t last = 0;
    while (reader.read_next(frame)) last = frame.step;
    CHECK(last == 70);
    CHECK_FALSE(std::filesystem::exists(options.output_dir / "snapshots.csv"));
}

TEST_CASE("Diagnostics report conserved quantities", "[simulation]") {
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.file("run");
    options.write_csv = false;
    options.write_binary = false;

    const auto result = eh::run_simulation(
        two_body_scenario(2000, 100, eh::IntegratorKind::VelocityVerlet), options);

    CHECK(result.max_energy_drift < 1e-6);
    CHECK(result.final_state.total_energy == Approx(result.initial.total_energy).epsilon(1e-6));
    CHECK(eh::norm(result.final_state.momentum) < 1e-10);
    CHECK(result.final_bodies.size() == 2);
    CHECK(count_lines(options.output_dir / "diagnostics.csv") == 1 + 2001);
}

TEST_CASE("The progress callback fires once per step", "[simulation]") {
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.file("run");
    options.write_csv = false;
    options.write_binary = false;

    std::size_t calls = 0;
    std::size_t last = 0;
    options.on_step = [&](std::size_t step, std::size_t total) {
        ++calls;
        last = step;
        CHECK(total == 30);
    };
    eh::run_simulation(two_body_scenario(30, 10, eh::IntegratorKind::Leapfrog), options);
    CHECK(calls == 30);
    CHECK(last == 30);
}

TEST_CASE("The thread count does not change the result", "[simulation][N1]") {
    eh::testing::TempDir dir;
    RunOptions options;
    options.write_csv = false;
    options.write_binary = false;

    auto cluster = [&](int threads) {
        const auto toml = R"(
[simulation]
integrator = "velocity_verlet"
dt = 0.001
steps = 50
softening = 0.05
)" + std::string("threads = ") + std::to_string(threads) + "\n";
        std::string text = toml;
        for (int i = 0; i < 200; ++i) {
            const double x = (i % 7) - 3.0 + 0.01 * i;
            const double y = (i % 5) - 2.0 - 0.02 * i;
            text += "\n[[body]]\nmass = 1.0\nposition = [" + std::to_string(x) + ", " +
                    std::to_string(y) + ", " + std::to_string(0.1 * (i % 11)) + "]\n";
        }
        return eh::parse_scenario(text);
    };

    options.output_dir = dir.file("a");
    const auto a = eh::run_simulation(cluster(1), options);
    options.output_dir = dir.file("b");
    const auto b = eh::run_simulation(cluster(4), options);

    for (std::size_t i = 0; i < a.final_bodies.size(); ++i) {
        CHECK(eh::norm(a.final_bodies.position(i) - b.final_bodies.position(i)) < 1e-12);
    }
}

TEST_CASE("An unwritable output directory is reported", "[simulation][validation]") {
    eh::testing::TempDir dir;
    const auto blocker = dir.file("file");
    std::ofstream(blocker) << "x";

    RunOptions options;
    options.output_dir = blocker / "sub";  // a directory cannot be created below a file
    CHECK_THROWS(eh::run_simulation(
        two_body_scenario(10, 5, eh::IntegratorKind::Leapfrog), options));
}
