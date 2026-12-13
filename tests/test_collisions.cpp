// Collisions: detection, merging, energy accounting, step limiter (spec 002 R11-R16).

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/error.hpp"
#include "orbit_helpers.hpp"
#include "physics/collisions.hpp"
#include "physics/diagnostics.hpp"
#include "physics/hermite.hpp"
#include "random_helpers.hpp"

using Catch::Approx;
using eh::Bodies;
using eh::CollisionMethod;
using eh::CollisionPair;
using eh::CollisionSystem;
using eh::GravityParams;
using eh::Vec3;

namespace {

/// Cluster where bodies have a radius, so that a fraction of them overlap.
Bodies radius_cluster(std::size_t n, unsigned long long seed, double radius) {
    Bodies b = eh::testing::make_cluster(n, seed);
    for (auto& r : b.radii()) r = radius;
    return b;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> id_pairs(const Bodies& b,
                                                              const std::vector<CollisionPair>& p) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    for (const auto& c : p) out.emplace_back(b.id(c.a), b.id(c.b));
    return out;
}

/// Brute-force reference, written independently of the library.
std::vector<std::pair<std::uint32_t, std::uint32_t>> reference_pairs(const Bodies& b) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    for (std::size_t i = 0; i < b.size(); ++i) {
        for (std::size_t j = i + 1; j < b.size(); ++j) {
            if (b.radius(i) <= 0.0 || b.radius(j) <= 0.0) continue;
            const double d = eh::norm(b.position(i) - b.position(j));
            if (d < b.radius(i) + b.radius(j)) {
                auto x = b.id(i), y = b.id(j);
                out.emplace_back(std::min(x, y), std::max(x, y));
            }
        }
    }
    std::sort(out.begin(), out.end());
    return out;
}

GravityParams gravity(double softening = 0.0, int threads = 1) {
    GravityParams p;
    p.softening = softening;
    p.threads = threads;
    return p;
}

}  // namespace

TEST_CASE("Detection matches a brute-force reference, for both methods", "[collisions][A12]") {
    const Bodies bodies = radius_cluster(800, 21, 0.08);
    const auto expected = reference_pairs(bodies);
    REQUIRE(expected.size() > 5);  // the scenario really has collisions

    eh::CollisionDetector detector;
    for (auto method : {CollisionMethod::Direct, CollisionMethod::Tree}) {
        for (int threads : {1, 2, 4, 8}) {
            INFO("method " << (method == CollisionMethod::Direct ? "direct" : "tree")
                           << ", threads " << threads);
            const auto& found = detector.detect(bodies, method, threads);
            CHECK(id_pairs(bodies, found) == expected);  // same pairs in the same order
        }
    }
}

TEST_CASE("Radius 0 bodies never collide, touching bodies do not", "[collisions]") {
    eh::CollisionDetector detector;
    Bodies b;
    b.add(1.0, {0, 0, 0}, {}, 0.0);
    b.add(1.0, {0.1, 0, 0}, {}, 5.0);  // a big body overlapping a point: still no collision
    b.add(1.0, {100, 0, 0}, {}, 1.0);
    b.add(1.0, {102, 0, 0}, {}, 1.0);  // exactly touching: distance == sum of radii
    for (auto m : {CollisionMethod::Direct, CollisionMethod::Tree}) {
        CHECK(detector.detect(b, m, 1).empty());
    }
    b.add(1.0, {101.0, 0, 0}, {}, 0.1);  // now overlaps both neighbours
    for (auto m : {CollisionMethod::Direct, CollisionMethod::Tree}) {
        CHECK(detector.detect(b, m, 1).size() == 2);
    }
}

TEST_CASE("Detection edge cases", "[collisions]") {
    eh::CollisionDetector detector;
    CHECK(detector.detect(Bodies{}, CollisionMethod::Tree, 1).empty());
    Bodies one;
    one.add(1.0, {}, {}, 1.0);
    CHECK(detector.detect(one, CollisionMethod::Direct, 1).empty());
    CHECK(detector.detect(one, CollisionMethod::Tree, 1).empty());

    Bodies same;  // two bodies at the same point
    same.add(1.0, {1, 1, 1}, {}, 0.5);
    same.add(2.0, {1, 1, 1}, {}, 0.5);
    CHECK(detector.detect(same, CollisionMethod::Tree, 1).size() == 1);
}

TEST_CASE("A merge conserves mass, momentum and centre of mass", "[collisions][A12]") {
    Bodies b;
    b.add(3.0, {0, 0, 0}, {1, 0, 0}, 1.0);
    b.add(1.0, {1.0, 0, 0}, {-3, 2, 0}, 1.0);  // overlaps (distance 1 < 2)
    b.add(5.0, {50, 0, 0}, {0, 1, 0}, 1.0);    // far away, untouched
    const auto before = eh::compute_diagnostics(b, gravity());
    auto com_x = [](const Bodies& x) {
        double m = 0.0, mx = 0.0;
        for (std::size_t i = 0; i < x.size(); ++i) {
            m += x.mass(i);
            mx += x.mass(i) * x.px()[i];
        }
        return std::make_pair(m, mx / m);
    };
    const auto [mass0, com0] = com_x(b);

    CollisionSystem system(CollisionMethod::Direct, gravity());
    const auto report = system.resolve(b);
    const auto after = eh::compute_diagnostics(b, gravity());

    CHECK(report.merges == 1);
    REQUIRE(b.size() == 2);
    CHECK(b.id(0) == 0);  // the heavier body keeps its id and its slot
    CHECK(b.id(1) == 2);  // order of the others is preserved, ids are not reused
    CHECK(b.mass(0) == 4.0);
    const auto [mass1, com1] = com_x(b);
    CHECK(mass1 == mass0);
    CHECK(com1 == Approx(com0).epsilon(1e-14));
    CHECK(after.momentum.x == Approx(before.momentum.x).margin(1e-13));
    CHECK(after.momentum.y == Approx(before.momentum.y).margin(1e-13));
    CHECK(after.momentum.z == Approx(before.momentum.z).margin(1e-13));
    CHECK(after.total_energy <= before.total_energy);  // a merge dissipates, never creates, energy
    CHECK(b.radius(0) == Approx(std::cbrt(2.0)).epsilon(1e-14));  // volume conserving
    CHECK(b.position(0).x == Approx(0.25).epsilon(1e-14));
}

TEST_CASE("A12: the energy ledger balances exactly across a merge", "[collisions][A12]") {
    // Cluster with many bodies, so the potential with third bodies matters.
    Bodies b = radius_cluster(200, 5, 0.25);
    const GravityParams g = gravity(0.02);
    const double e0 = eh::compute_diagnostics(b, g).total_energy;

    CollisionSystem system(CollisionMethod::Tree, g);
    const auto report = system.resolve(b);
    REQUIRE(report.merges > 0);
    const double e1 = eh::compute_diagnostics(b, g).total_energy;

    // E_after + lost = E_before to round-off.
    CHECK(e1 + system.lost_energy() == Approx(e0).epsilon(1e-12));
    CHECK(system.lost_energy() == report.lost_energy);
    CHECK(system.total_merges() == report.merges);
}

TEST_CASE("A12: merges are identical for any thread count and both methods", "[collisions][A12][N1]") {
    const Bodies original = radius_cluster(600, 33, 0.09);
    auto run = [&](CollisionMethod m, int threads) {
        Bodies b = original;
        CollisionSystem s(m, gravity(0.01, threads));
        s.resolve(b);
        return std::make_pair(b, s.lost_energy());
    };
    const auto [ref, ref_lost] = run(CollisionMethod::Direct, 1);
    REQUIRE(ref.size() < original.size());

    for (auto m : {CollisionMethod::Direct, CollisionMethod::Tree}) {
        for (int threads : {1, 2, 4, 8}) {
            INFO("threads " << threads);
            const auto [b, lost] = run(m, threads);
            REQUIRE(b.size() == ref.size());
            CHECK(std::memcmp(b.px().data(), ref.px().data(), b.size() * sizeof(double)) == 0);
            CHECK(std::memcmp(b.vy().data(), ref.vy().data(), b.size() * sizeof(double)) == 0);
            CHECK(std::memcmp(b.masses().data(), ref.masses().data(), b.size() * sizeof(double)) == 0);
            CHECK(b.ids() == ref.ids());
            CHECK(std::memcmp(&lost, &ref_lost, sizeof(double)) == 0);
        }
    }
}

TEST_CASE("Chains of overlaps merge without double counting", "[collisions]") {
    // Three bodies in a row: 0-1 and 1-2 overlap, 0-2 do not. Equal masses.
    Bodies b;
    b.add(1.0, {0.0, 0, 0}, {}, 0.6);
    b.add(1.0, {1.0, 0, 0}, {}, 0.6);
    b.add(1.0, {2.0, 0, 0}, {}, 0.6);
    CollisionSystem system(CollisionMethod::Direct, gravity());
    const auto r = system.resolve(b);
    // 0 and 1 merge first (tie: smaller id survives, centre 0.5, radius 0.6*2^(1/3)=0.756);
    // body 2 is then at 1.5 from the merged one: 1.5 > 0.756+0.6, so it stays.
    CHECK(r.merges == 1);
    CHECK(b.size() == 2);
    CHECK(b.mass(0) == 2.0);
    CHECK(b.id(0) == 0);
    CHECK(b.id(1) == 2);
    // The merge itself caused no cascade: a later call handles anything new.
    CHECK(system.resolve(b).merges == 0);
}

TEST_CASE("Merging with massless bodies and softening is finite", "[collisions]") {
    Bodies b;
    b.add(0.0, {0, 0, 0}, {1, 0, 0}, 1.0);
    b.add(0.0, {0.5, 0, 0}, {3, 0, 0}, 1.0);
    CollisionSystem system(CollisionMethod::Direct, gravity(0.1));
    CHECK(system.resolve(b).merges == 1);
    REQUIRE(b.size() == 1);
    CHECK(b.velocity(0).x == 2.0);  // plain mean when the total mass is zero
    CHECK(std::isfinite(system.lost_energy()));
}

TEST_CASE("Collision system validates gravity parameters", "[collisions][validation]") {
    Bodies b;
    b.add(1.0, {}, {}, 1.0);
    GravityParams bad;
    bad.G = -1.0;
    CHECK_THROWS_AS(CollisionSystem(CollisionMethod::Direct, bad).resolve(b), eh::ValidationError);
    bad = GravityParams{};
    bad.softening = -0.1;
    CHECK_THROWS_AS(CollisionSystem(CollisionMethod::Direct, bad).resolve(b), eh::ValidationError);

    std::vector<std::uint8_t> wrong(5, 0);
    CHECK_THROWS_AS(b.remove_flagged(wrong), eh::ValidationError);
}

TEST_CASE("Bodies::remove_flagged keeps order and ids", "[collisions]") {
    Bodies b = eh::testing::make_cluster(6, 1);
    const auto id2 = b.id(2);
    const double x5 = b.px()[5];
    std::vector<std::uint8_t> flags = {1, 0, 0, 1, 1, 0};
    CHECK(b.remove_flagged(flags) == 3);
    REQUIRE(b.size() == 3);
    CHECK(b.id(1) == id2);
    CHECK(b.px()[2] == x5);
    CHECK(b.remove_flagged(std::vector<std::uint8_t>(3, 0)) == 0);
    CHECK(b.remove_flagged(std::vector<std::uint8_t>(3, 1)) == 3);
    CHECK(b.size() == 0);
}

TEST_CASE("A13: the step limiter", "[collisions][A13]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {1, 0, 0}, 0.5);
    b.add(1.0, {10, 0, 0}, {-1, 0, 0}, 0.5);  // closing at speed 2, gap 9
    // max(9/4, 1.0/10) / 2 = 1.125
    CHECK(eh::collision_step_limit(b, 1) == Approx(1.125).epsilon(1e-14));

    // Very small gap: the second term (reach/10) wins over gap/4.
    b.set_position(1, {1.0 + 1e-6, 0, 0});
    CHECK(eh::collision_step_limit(b, 1) == Approx(0.1 / 2.0).epsilon(1e-6));

    // Separating, overlapping or radius 0: no limit.
    Bodies sep;
    sep.add(1.0, {0, 0, 0}, {-1, 0, 0}, 0.5);
    sep.add(1.0, {10, 0, 0}, {1, 0, 0}, 0.5);
    CHECK(std::isinf(eh::collision_step_limit(sep, 1)));
    Bodies points;
    points.add(1.0, {0, 0, 0}, {1, 0, 0}, 0.0);
    points.add(1.0, {10, 0, 0}, {-1, 0, 0}, 0.0);
    CHECK(std::isinf(eh::collision_step_limit(points, 1)));
    CHECK(std::isinf(eh::collision_step_limit(Bodies{}, 1)));

    // Independent of the thread count.
    const Bodies cluster = radius_cluster(300, 8, 0.05);
    const double ref = eh::collision_step_limit(cluster, 1);
    for (int t : {2, 4, 8}) CHECK(eh::collision_step_limit(cluster, t) == ref);
}

TEST_CASE("A13: two bodies on a collision course do merge, and none tunnel", "[collisions][A13]") {
    // Head-on, fast, with a large step cap: only the limiter prevents tunnelling.
    Bodies b;
    b.add(1.0, {-5, 0, 0}, {2, 0, 0}, 0.2);
    b.add(1.0, {5, 0, 0}, {-2, 0, 0}, 0.2);
    const GravityParams g = gravity(0.0);
    const eh::DirectForce force(g);

    eh::Accelerations acc;
    eh::Jerks jerk;
    eh::AdaptiveHermite4 stepper(0.02, 1.0);
    stepper.start(b, acc, jerk, force);
    CollisionSystem system(CollisionMethod::Direct, g);

    double t = 0.0;
    std::size_t guard = 0;
    while (b.size() > 1 && t < 10.0 && ++guard < 100000) {
        t += 0.05;
        while (stepper.time() < t) {
            stepper.step_toward(t, b, acc, jerk, force,
                                [&](const Bodies& x) { return eh::collision_step_limit(x, 1); });
            if (system.resolve(b).merges > 0) stepper.restart(b, acc, jerk, force);
        }
    }
    CHECK(b.size() == 1);           // it terminated: no Zeno behaviour
    CHECK(system.total_merges() == 1);
    CHECK(t < 3.5);                 // they meet at about t = 2.4
    CHECK(b.mass(0) == 2.0);
}

TEST_CASE("A16: a fast grazing fly-by tunnels with a fixed step but merges with the limiter",
          "[collisions][A16]") {
    // Two small bodies pass each other at a distance below the sum of the radii
    // (0.3 < 0.4) with a relative speed of 100: at dt = 0.01 they cover 1.0 per step,
    // far more than the 0.4 they need to overlap, so a fixed step can skip the contact.
    auto make = [] {
        Bodies b;
        b.add(1.0, {-25.25, 0.0, 0.0}, {50, 0, 0}, 0.2);
        b.add(1.0, {25.25, 0.3, 0.0}, {-50, 0, 0}, 0.2);
        return b;
    };
    const GravityParams g = gravity(0.0);
    const eh::DirectForce force(g);

    // Fixed step: Velocity Verlet, resolve after every step as the driver would.
    {
        Bodies b = make();
        CollisionSystem system(CollisionMethod::Direct, g);
        eh::Accelerations acc;
        force.compute(b, acc);
        eh::VelocityVerlet verlet;
        for (int i = 0; i < 100; ++i) {  // t = 1.0, the closest approach is at t = 0.2525, between samples
            verlet.step(b, acc, force, 0.01);
            if (system.resolve(b).merges > 0) force.compute(b, acc);
        }
        CHECK(system.total_merges() == 0);  // tunnelled
    }
    // With the limiter the same encounter is caught.
    {
        Bodies b = make();
        CollisionSystem system(CollisionMethod::Direct, g);
        eh::Accelerations acc;
        eh::Jerks jerk;
        eh::AdaptiveHermite4 stepper(0.02, 0.01);
        stepper.start(b, acc, jerk, force);
        double t = 0.0;
        for (int i = 0; i < 100 && system.total_merges() == 0; ++i) {
            t += 0.01;
            while (stepper.time() < t) {  // detection after every step (R12)
                stepper.step_toward(t, b, acc, jerk, force,
                                    [&](const Bodies& x) { return eh::collision_step_limit(x, 1); });
                if (system.resolve(b).merges > 0) stepper.restart(b, acc, jerk, force);
            }
        }
        CHECK(system.total_merges() == 1);
    }
}
