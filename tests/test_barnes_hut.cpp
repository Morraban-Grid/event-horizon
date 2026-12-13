// Barnes-Hut force model (spec 002: A1, A2, A3, A6).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/error.hpp"
#include "io/cluster.hpp"
#include "physics/barnes_hut.hpp"
#include "physics/diagnostics.hpp"
#include "physics/integrators.hpp"
#include "random_helpers.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::BarnesHutForce;
using eh::Bodies;
using eh::DirectForce;
using eh::GravityParams;
using eh::Vec3;

namespace {

GravityParams params(double softening = 0.05, int threads = 0) {
    GravityParams p;
    p.softening = softening;
    p.threads = threads;
    return p;
}

/// sqrt(sum |a - ref|^2 / sum |ref|^2): the RMS error normalised by the RMS
/// reference acceleration (a per-body ratio would blow up near the centre of a
/// cluster where the force is almost zero).
double rms_relative_error(const Accelerations& a, const Accelerations& ref) {
    double num = 0.0;
    double den = 0.0;
    for (std::size_t i = 0; i < ref.size(); ++i) {
        num += eh::norm2(a[i] - ref[i]);
        den += eh::norm2(ref[i]);
    }
    return std::sqrt(num / den);
}

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

Bodies uniform_sphere(std::size_t n, unsigned long long seed, double softening) {
    eh::ClusterOptions o;
    o.bodies = n;
    o.seed = seed;
    o.softening = softening;
    return eh::make_random_cluster(o).bodies;
}

}  // namespace

TEST_CASE("A1: theta = 0 reproduces the direct sum", "[barnes-hut][A1]") {
    for (double softening : {0.0, 0.05}) {
        INFO("softening = " << softening);
        const Bodies bodies = eh::testing::make_cluster(800, 21);
        Accelerations direct;
        Accelerations tree;
        DirectForce(params(softening)).compute(bodies, direct);
        BarnesHutForce(params(softening), 0.0).compute(bodies, tree);

        CHECK(rms_relative_error(tree, direct) < 1e-12);
        for (std::size_t i = 0; i < bodies.size(); ++i) {
            const double scale = std::max(eh::norm(direct[i]), 1e-300);
            REQUIRE(eh::norm(tree[i] - direct[i]) / scale < 1e-10);
        }
    }
}

TEST_CASE("Two bodies are exact for any theta", "[barnes-hut]") {
    // The root contains both bodies, so it is always opened: no approximation.
    Bodies b;
    b.add(2.0, {0, 0, 0}, {});
    b.add(3.0, {2, 0, 0}, {});

    for (double theta : {0.0, 0.5, 1.0, 2.0}) {
        INFO("theta = " << theta);
        Accelerations acc;
        BarnesHutForce(params(0.0), theta).compute(b, acc);
        CHECK(acc[0].x == Approx(3.0 / 4.0));
        CHECK(acc[1].x == Approx(-2.0 / 4.0));
        CHECK(acc[0].y == 0.0);
    }
}

TEST_CASE("A single body feels no force and an empty system is fine", "[barnes-hut]") {
    Bodies one;
    one.add(5.0, {1, 2, 3}, {});
    Accelerations acc;
    BarnesHutForce(params(), 0.5).compute(one, acc);
    REQUIRE(acc.size() == 1);
    CHECK(acc[0] == Vec3{0, 0, 0});

    BarnesHutForce(params(), 0.5).compute(Bodies{}, acc);
    CHECK(acc.size() == 0);
}

TEST_CASE("Coincident bodies give finite forces equal to the direct sum", "[barnes-hut]") {
    Bodies b;
    for (int i = 0; i < 20; ++i) b.add(1.0, {1, 1, 1}, {});
    for (int i = 0; i < 5; ++i) b.add(1.0, {3, 0, 0}, {});

    for (double softening : {0.0, 0.1}) {
        Accelerations direct;
        Accelerations tree;
        DirectForce(params(softening)).compute(b, direct);
        BarnesHutForce(params(softening), 0.5).compute(b, tree);
        for (std::size_t i = 0; i < b.size(); ++i) {
            REQUIRE(std::isfinite(tree.ax[i]));
            CHECK(eh::norm(tree[i] - direct[i]) <= 0.35 * eh::norm(direct[i]) + 1e-12);
        }
        // Bodies that coincide feel no force from each other, so with theta = 0 it is exact.
        Accelerations exact;
        BarnesHutForce(params(softening), 0.0).compute(b, exact);
        CHECK(rms_relative_error(exact, direct) < 1e-12);
    }
}

TEST_CASE("Zero-mass particles feel the tree force but exert none", "[barnes-hut]") {
    Bodies b = eh::testing::make_cluster(200, 3);
    b.add(0.0, {20, 20, 20}, {});  // far-away test particle

    Accelerations direct;
    Accelerations tree;
    DirectForce(params()).compute(b, direct);
    BarnesHutForce(params(), 0.3).compute(b, tree);
    CHECK(rms_relative_error(tree, direct) < 5e-2);
}

TEST_CASE("A2: error decreases with theta and meets the targets", "[barnes-hut][A2]") {
    const Bodies bodies = uniform_sphere(10000, 42, 0.05);
    GravityParams p = params(0.05);
    Accelerations direct;
    DirectForce(p).compute(bodies, direct);

    double previous = 1e300;
    double error_05 = 0.0;
    double error_03 = 0.0;
    for (double theta : {1.0, 0.7, 0.5, 0.3, 0.1}) {
        Accelerations tree;
        BarnesHutForce(p, theta).compute(bodies, tree);
        const double error = rms_relative_error(tree, direct);
        INFO("theta = " << theta << ", rms relative error = " << error);
        CHECK(error < previous);
        previous = error;
        if (theta == 0.5) error_05 = error;
        if (theta == 0.3) error_03 = error;
    }
    CHECK(error_05 < 1e-2);
    CHECK(error_03 < 2.5e-3);
}

TEST_CASE("A3: accelerations are bitwise identical for any thread count", "[barnes-hut][A3][N1]") {
    // The traversal is what runs in parallel here. The parallel tree build is
    // covered separately: test_octree.cpp proves it produces the identical tree.
    const Bodies bodies = uniform_sphere(5000, 7, 0.05);

    Accelerations reference;
    BarnesHutForce(params(0.05, 1), 0.5).compute(bodies, reference);

    for (int threads : {1, 2, 4, 8}) {
        INFO("threads = " << threads);
        Accelerations acc;
        BarnesHutForce(params(0.05, threads), 0.5).compute(bodies, acc);
        CHECK(same_bits(acc.ax, reference.ax));
        CHECK(same_bits(acc.ay, reference.ay));
        CHECK(same_bits(acc.az, reference.az));
    }
}

TEST_CASE("Invalid Barnes-Hut parameters are rejected", "[barnes-hut][validation]") {
    Bodies b;
    b.add(1.0, {}, {});
    b.add(1.0, {1, 0, 0}, {});
    Accelerations acc;

    for (double theta : {-0.1, 2.5, std::nan("")}) {
        CHECK_THROWS_AS(BarnesHutForce(params(), theta).compute(b, acc), eh::ValidationError);
    }
    GravityParams bad = params();
    bad.softening = -1.0;
    CHECK_THROWS_AS(BarnesHutForce(bad, 0.5).compute(b, acc), eh::ValidationError);
    bad = params();
    bad.G = 0.0;
    CHECK_THROWS_AS(BarnesHutForce(bad, 0.5).compute(b, acc), eh::ValidationError);
    bad = params();
    bad.threads = -1;
    CHECK_THROWS_AS(BarnesHutForce(bad, 0.5).compute(b, acc), eh::ValidationError);
}

TEMPLATE_TEST_CASE("Barnes-Hut works with every integrator", "[barnes-hut][integrators]",
                   eh::Leapfrog, eh::VelocityVerlet) {
    Bodies bodies = uniform_sphere(300, 9, 0.05);
    const BarnesHutForce force(params(0.05), 0.5);
    Accelerations acc;
    force.compute(bodies, acc);

    const auto start = eh::compute_diagnostics(bodies, force.params());
    TestType integrator;
    for (int i = 0; i < 100; ++i) integrator.step(bodies, acc, force, 1e-3);
    const auto end = eh::compute_diagnostics(bodies, force.params());

    CHECK(eh::relative_energy_drift(start.total_energy, end.total_energy) < 1e-3);
}

TEST_CASE("A6: momentum is conserved only approximately by Barnes-Hut", "[barnes-hut][A6]") {
    Bodies bodies = uniform_sphere(1000, 11, 0.05);
    const BarnesHutForce force(params(0.05), 0.5);
    Accelerations acc;
    force.compute(bodies, acc);

    eh::VelocityVerlet integrator;
    for (int i = 0; i < 1000; ++i) integrator.step(bodies, acc, force, 1e-3);

    const auto d = eh::compute_diagnostics(bodies, force.params());
    double scale = 0.0;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        scale += bodies.mass(i) * eh::norm(bodies.velocity(i));
    }
    const double ratio = eh::norm(d.momentum) / scale;
    INFO("measured |P| / sum(m|v|) after 1000 steps = " << ratio);
    CHECK(ratio < 5e-4);

    // Direct summation, in contrast, conserves it to round-off.
    Bodies direct_bodies = uniform_sphere(1000, 11, 0.05);
    const DirectForce direct(params(0.05));
    Accelerations dacc;
    direct.compute(direct_bodies, dacc);
    eh::VelocityVerlet vv;
    for (int i = 0; i < 1000; ++i) vv.step(direct_bodies, dacc, direct, 1e-3);
    const auto dd = eh::compute_diagnostics(direct_bodies, direct.params());
    CHECK(eh::norm(dd.momentum) / scale < 1e-10);
}
