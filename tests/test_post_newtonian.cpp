// The 1PN (EIH) force kernel (spec 003 R2, R3, R5; A1, A2, A5).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/error.hpp"
#include "physics/force_model.hpp"
#include "physics/gravity.hpp"
#include "physics/post_newtonian.hpp"
#include "pn_reference.hpp"
#include "random_helpers.hpp"

using eh::Accelerations;
using eh::Bodies;
using eh::GravityParams;
using eh::PostNewtonianForce;
using eh::Vec3;

namespace {

GravityParams params(double softening = 0.0, int threads = 1) {
    GravityParams p;
    p.softening = softening;
    p.threads = threads;
    return p;
}

Bodies bodies_from(const eh::testing::PnReference& ref) {
    Bodies b;
    for (std::size_t i = 0; i < ref.m.size(); ++i) {
        b.add(ref.m[i], {ref.x[i][0], ref.x[i][1], ref.x[i][2]}, {ref.v[i][0], ref.v[i][1], ref.v[i][2]});
    }
    return b;
}

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

}  // namespace

TEST_CASE("PostNewtonianForce is a force model", "[pn][concepts]") {
    STATIC_REQUIRE(eh::ForceModel<PostNewtonianForce>);
    STATIC_REQUIRE_FALSE(eh::JerkForceModel<PostNewtonianForce>);
}

TEST_CASE("The 1PN correction matches the symbolic EIH derivation", "[pn][A2]") {
    // Reference values come from tools/derive_1pn.py (Euler-Lagrange equations of the EIH
    // Lagrangian, solved to 1PN). With c = 1 and G = 1 the kernel returns a_N + A exactly.
    for (const auto& ref : eh::testing::pn_references()) {
        INFO(ref.m.size() << " bodies");
        const Bodies bodies = bodies_from(ref);
        Accelerations newtonian;
        eh::compute_accelerations(bodies, params(), newtonian);
        Accelerations pn;
        PostNewtonianForce(params(), 1.0).compute(bodies, pn);

        for (std::size_t i = 0; i < bodies.size(); ++i) {
            const Vec3 expected{ref.correction[i][0], ref.correction[i][1], ref.correction[i][2]};
            const Vec3 got = pn[i] - newtonian[i];
            const double scale = eh::norm(expected) + eh::norm(newtonian[i]);
            CHECK(eh::norm(got - expected) < 1e-12 * scale);
            CHECK(eh::norm(expected) > 1e-3);  // the reference is not trivially zero
        }
    }
}

TEST_CASE("The 1PN energy and momentum terms match the symbolic derivation", "[pn][A4]") {
    for (const auto& ref : eh::testing::pn_references()) {
        const Bodies bodies = bodies_from(ref);
        const auto t = eh::compute_post_newtonian_terms(bodies, params());
        CHECK(t.energy == Catch::Approx(ref.energy_term).epsilon(1e-12));
        const auto close = [](double got, double expected) {
            return got == Catch::Approx(expected).epsilon(1e-12).margin(1e-14);
        };
        CHECK(close(t.momentum.x, ref.momentum_term[0]));
        CHECK(close(t.momentum.y, ref.momentum_term[1]));
        CHECK(close(t.momentum.z, ref.momentum_term[2]));
    }
}

TEST_CASE("A2: two bodies match Blanchet's closed 1PN formula", "[pn][A2]") {
    // Blanchet, Living Rev. Relativity 17 (2014), the 1PN two-body acceleration, written
    // here independently of the kernel (body 1 = index 0, n12 = (x1 - x2) / r12).
    Bodies b;
    b.add(1.7, {0.3, -0.2, 0.9}, {0.4, -0.7, 0.1});
    b.add(0.6, {-1.1, 0.8, 0.2}, {-0.3, 0.5, 0.9});

    const double c = 1.0;
    Accelerations pn;
    PostNewtonianForce(params(), c).compute(b, pn);
    Accelerations newtonian;
    eh::compute_accelerations(b, params(), newtonian);

    const double m1 = 1.7, m2 = 0.6;
    const Vec3 x1 = b.position(0), x2 = b.position(1), v1 = b.velocity(0), v2 = b.velocity(1);
    const Vec3 d = x1 - x2;
    const double r = eh::norm(d);
    const Vec3 n12 = d / r;
    const Vec3 v12 = v1 - v2;
    const double radial = 5.0 * m1 * m2 / (r * r * r) + 4.0 * m2 * m2 / (r * r * r) +
                          m2 / (r * r) * (1.5 * eh::dot(n12, v2) * eh::dot(n12, v2) - eh::norm2(v1) +
                                          4.0 * eh::dot(v1, v2) - 2.0 * eh::norm2(v2));
    const double along = m2 / (r * r) * (4.0 * eh::dot(n12, v1) - 3.0 * eh::dot(n12, v2));
    const Vec3 a1 = radial * n12 + along * v12;
    CHECK(eh::norm((pn[0] - newtonian[0]) - a1) < 1e-12 * eh::norm(a1));

    // Body 2: exchange the labels (n21 = -n12, v21 = -v12).
    const double radial2 = 5.0 * m1 * m2 / (r * r * r) + 4.0 * m1 * m1 / (r * r * r) +
                           m1 / (r * r) * (1.5 * eh::dot(-n12, v1) * eh::dot(-n12, v1) - eh::norm2(v2) +
                                           4.0 * eh::dot(v1, v2) - 2.0 * eh::norm2(v1));
    const double along2 = m1 / (r * r) * (4.0 * eh::dot(-n12, v2) - 3.0 * eh::dot(-n12, v1));
    const Vec3 a2 = radial2 * (-n12) + along2 * (-v12);
    CHECK(eh::norm((pn[1] - newtonian[1]) - a2) < 1e-12 * eh::norm(a2));
}

TEST_CASE("A1: with a huge speed of light the kernel is Newtonian", "[pn][A1]") {
    const Bodies bodies = eh::testing::make_cluster(200, 5);
    Accelerations newtonian;
    eh::compute_accelerations(bodies, params(0.05), newtonian);
    Accelerations pn;
    PostNewtonianForce(params(0.05), 1e12).compute(bodies, pn);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        CHECK(eh::norm(pn[i] - newtonian[i]) <= 1e-15 * eh::norm(newtonian[i]));
    }
}

TEST_CASE("The correction scales as 1/c^2", "[pn]") {
    const Bodies bodies = eh::testing::make_cluster(30, 2);
    Accelerations newtonian, at10, at20;
    eh::compute_accelerations(bodies, params(0.05), newtonian);
    PostNewtonianForce(params(0.05), 10.0).compute(bodies, at10);
    PostNewtonianForce(params(0.05), 20.0).compute(bodies, at20);
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const Vec3 c10 = at10[i] - newtonian[i];
        const Vec3 c20 = at20[i] - newtonian[i];
        CHECK(eh::norm(c10 - 4.0 * c20) < 1e-9 * eh::norm(c10));
    }
}

TEST_CASE("A5: 1PN accelerations are bitwise identical for any thread count", "[pn][A5][N1]") {
    const Bodies bodies = eh::testing::make_cluster(500, 9);
    Accelerations reference;
    PostNewtonianForce(params(0.05, 1), 5.0).compute(bodies, reference);
    for (int threads : {2, 4, 8}) {
        INFO("threads = " << threads);
        Accelerations got;
        PostNewtonianForce(params(0.05, threads), 5.0).compute(bodies, got);
        CHECK(same_bits(got.ax, reference.ax));
        CHECK(same_bits(got.ay, reference.ay));
        CHECK(same_bits(got.az, reference.az));
    }
}

TEST_CASE("The kernel can be reused with a different number of bodies", "[pn]") {
    PostNewtonianForce force(params(0.05), 5.0);
    Accelerations a;
    force.compute(eh::testing::make_cluster(50, 1), a);
    CHECK(a.size() == 50);
    force.compute(eh::testing::make_cluster(20, 2), a);  // fewer bodies after merges
    CHECK(a.size() == 20);
    for (double v : a.ax) CHECK(std::isfinite(v));
}

TEST_CASE("1PN kernel edge cases and validation", "[pn][validation]") {
    PostNewtonianForce force(params(), 3.0);
    Accelerations out;

    force.compute(Bodies{}, out);
    CHECK(out.size() == 0);

    Bodies one;
    one.add(5.0, {1, 2, 3}, {4, 5, 6});
    force.compute(one, out);
    CHECK(out[0] == Vec3{0, 0, 0});

    Bodies coincident;  // no softening: a coincident pair is skipped, as in the Newtonian kernel
    coincident.add(1.0, {1, 1, 1}, {0, 0, 0});
    coincident.add(1.0, {1, 1, 1}, {1, 0, 0});
    force.compute(coincident, out);
    CHECK(std::isfinite(out.ax[0]));

    CHECK_THROWS_AS(PostNewtonianForce(params(), 0.0), eh::ValidationError);
    CHECK_THROWS_AS(PostNewtonianForce(params(), -1.0), eh::ValidationError);
    CHECK_THROWS_AS(PostNewtonianForce(params(), std::nan("")), eh::ValidationError);
    GravityParams bad = params();
    bad.G = 0.0;
    CHECK_THROWS_AS(PostNewtonianForce(bad, 3.0).compute(one, out), eh::ValidationError);
    bad = params(-1.0);
    CHECK_THROWS_AS(PostNewtonianForce(bad, 3.0).compute(one, out), eh::ValidationError);
    CHECK_THROWS_AS(eh::compute_post_newtonian_terms(one, bad), eh::ValidationError);
}
