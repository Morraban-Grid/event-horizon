// Parallel execution: thread-count independence (N1) and reproducibility.

#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <vector>

#include "core/error.hpp"
#include "core/parallel.hpp"
#include "physics/diagnostics.hpp"
#include "physics/integrators.hpp"
#include "random_helpers.hpp"

using eh::Accelerations;
using eh::Bodies;
using eh::GravityParams;

namespace {

constexpr int kThreadCounts[] = {1, 2, 4, 8};

GravityParams with_threads(int threads) {
    GravityParams p;
    p.softening = 0.05;
    p.threads = threads;
    return p;
}

bool bitwise_equal(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

bool bitwise_equal(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() &&
           std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

struct RunResult {
    Bodies bodies;
    double energy = 0.0;
};

RunResult run_simulation(int threads, int steps) {
    RunResult r;
    r.bodies = eh::testing::make_cluster(300, 7);
    const GravityParams params = with_threads(threads);
    Accelerations acc;
    eh::compute_accelerations(r.bodies, params, acc);
    eh::VelocityVerlet integrator;
    for (int s = 0; s < steps; ++s) integrator.step(r.bodies, acc, params, 1e-3);
    r.energy = eh::compute_diagnostics(r.bodies, params).total_energy;
    return r;
}

double max_relative_difference(const std::vector<double>& a, const std::vector<double>& b) {
    double worst = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double scale = std::max(std::abs(a[i]), 1.0);
        worst = std::max(worst, std::abs(a[i] - b[i]) / scale);
    }
    return worst;
}

}  // namespace

TEST_CASE("Thread helpers", "[parallel]") {
    CHECK(eh::max_threads() >= 1);
    CHECK(eh::effective_threads(4, 10) == 1);  // small systems stay serial
    CHECK_THROWS_AS(eh::effective_threads(-1, 1000), eh::ValidationError);

    if (eh::openmp_enabled()) {
        CHECK(eh::effective_threads(4, 1000) == 4);
        CHECK(eh::effective_threads(0, 1000) == eh::max_threads());
    } else {
        CHECK(eh::effective_threads(4, 1000) == 1);
    }
}

TEST_CASE("Logical threads each run exactly once", "[parallel]") {
    for (int nt : {1, 3, 8}) {
        std::vector<int> hits(static_cast<std::size_t>(nt), 0);
        eh::for_each_logical_thread(nt, [&](int t) { ++hits[static_cast<std::size_t>(t)]; });
        for (int h : hits) CHECK(h == 1);
    }
}

TEST_CASE("Accelerations are bitwise identical for any thread count", "[parallel][N1]") {
    const Bodies bodies = eh::testing::make_cluster(1000, 42);

    Accelerations reference;
    eh::compute_accelerations(bodies, with_threads(1), reference);

    for (int threads : kThreadCounts) {
        Accelerations acc;
        eh::compute_accelerations(bodies, with_threads(threads), acc);
        CHECK(bitwise_equal(acc.ax, reference.ax));
        CHECK(bitwise_equal(acc.ay, reference.ay));
        CHECK(bitwise_equal(acc.az, reference.az));
    }
}

TEST_CASE("Diagnostics agree across thread counts within tolerance", "[parallel][N1]") {
    const Bodies bodies = eh::testing::make_cluster(1000, 42);
    const auto reference = eh::compute_diagnostics(bodies, with_threads(1));

    for (int threads : kThreadCounts) {
        const auto d = eh::compute_diagnostics(bodies, with_threads(threads));
        CHECK(eh::relative_energy_drift(reference.potential_energy, d.potential_energy) < 1e-12);
        CHECK(eh::relative_energy_drift(reference.total_energy, d.total_energy) < 1e-12);
        CHECK(bitwise_equal(reference.kinetic_energy, d.kinetic_energy));
    }
}

TEST_CASE("Whole simulation agrees across thread counts within tolerance", "[parallel][N1]") {
    const RunResult reference = run_simulation(1, 100);

    for (int threads : kThreadCounts) {
        const RunResult r = run_simulation(threads, 100);
        CHECK(max_relative_difference(r.bodies.px(), reference.bodies.px()) < 1e-12);
        CHECK(max_relative_difference(r.bodies.py(), reference.bodies.py()) < 1e-12);
        CHECK(max_relative_difference(r.bodies.vz(), reference.bodies.vz()) < 1e-12);
        CHECK(eh::relative_energy_drift(reference.energy, r.energy) < 1e-12);
    }
}

TEST_CASE("Results are bitwise reproducible for a fixed thread count", "[parallel][N1]") {
    for (int threads : kThreadCounts) {
        const RunResult a = run_simulation(threads, 50);
        const RunResult b = run_simulation(threads, 50);
        CHECK(bitwise_equal(a.bodies.px(), b.bodies.px()));
        CHECK(bitwise_equal(a.bodies.py(), b.bodies.py()));
        CHECK(bitwise_equal(a.bodies.pz(), b.bodies.pz()));
        CHECK(bitwise_equal(a.bodies.vx(), b.bodies.vx()));
        CHECK(bitwise_equal(a.energy, b.energy));
    }
}

TEST_CASE("Negative thread count is rejected by the force kernel", "[parallel][validation]") {
    const Bodies bodies = eh::testing::make_cluster(10, 1);
    Accelerations acc;
    GravityParams p;
    p.threads = -2;
    CHECK_THROWS_AS(eh::compute_accelerations(bodies, p, acc), eh::ValidationError);
}
