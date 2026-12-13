// Direct jerk kernel (spec 002 R7, T16).

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <vector>

#include "core/error.hpp"
#include "orbit_helpers.hpp"
#include "physics/barnes_hut.hpp"
#include "physics/force_model.hpp"
#include "physics/hermite.hpp"
#include "random_helpers.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::Bodies;
using eh::DirectForce;
using eh::GravityParams;
using eh::Jerks;
using eh::Vec3;

namespace {

GravityParams params(double softening, int threads = 0) {
    GravityParams p;
    p.softening = softening;
    p.threads = threads;
    return p;
}

bool same_bits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

}  // namespace

namespace {

/// True when Hermite4::step accepts force model F. Inside a template the failed
/// call is a substitution failure instead of a hard error.
template <class F>
constexpr bool hermite_accepts = requires(eh::Hermite4 h, Bodies& b, Accelerations& a, Jerks& j,
                                          const F& f, double dt) { h.step(b, a, j, f, dt); };

}  // namespace

TEST_CASE("Only the direct model provides jerks", "[jerk][concepts]") {
    STATIC_REQUIRE(eh::JerkForceModel<DirectForce>);
    STATIC_REQUIRE_FALSE(eh::JerkForceModel<eh::BarnesHutForce>);

    // spec 002 A11, library level: Hermite4 cannot be used with Barnes-Hut at all.
    STATIC_REQUIRE(hermite_accepts<DirectForce>);
    STATIC_REQUIRE_FALSE(hermite_accepts<eh::BarnesHutForce>);
}

TEST_CASE("The jerk kernel's accelerations equal the force kernel bit for bit", "[jerk]") {
    const Bodies bodies = eh::testing::make_cluster(400, 3);
    for (double softening : {0.0, 0.05}) {
        for (int threads : {1, 4}) {
            INFO("softening = " << softening << ", threads = " << threads);
            Accelerations expected;
            eh::compute_accelerations(bodies, params(softening, threads), expected);
            Accelerations acc;
            Jerks jerk;
            eh::compute_acceleration_and_jerk(bodies, params(softening, threads), acc, jerk);
            CHECK(same_bits(acc.ax, expected.ax));
            CHECK(same_bits(acc.ay, expected.ay));
            CHECK(same_bits(acc.az, expected.az));
        }
    }
}

TEST_CASE("Jerks are bitwise identical for any thread count", "[jerk][N1]") {
    const Bodies bodies = eh::testing::make_cluster(600, 8);
    Accelerations ref_acc;
    Jerks ref_jerk;
    eh::compute_acceleration_and_jerk(bodies, params(0.05, 1), ref_acc, ref_jerk);

    for (int threads : {1, 2, 4, 8}) {
        INFO("threads = " << threads);
        Accelerations acc;
        Jerks jerk;
        eh::compute_acceleration_and_jerk(bodies, params(0.05, threads), acc, jerk);
        CHECK(same_bits(jerk.ax, ref_jerk.ax));
        CHECK(same_bits(jerk.ay, ref_jerk.ay));
        CHECK(same_bits(jerk.az, ref_jerk.az));
        CHECK(same_bits(acc.ax, ref_acc.ax));
    }
}

TEST_CASE("The jerk is the time derivative of the acceleration", "[jerk]") {
    // Central finite difference of the acceleration along straight-line motion
    // x_i + v_i t, which is exactly what the jerk differentiates.
    Bodies bodies = eh::testing::make_cluster(60, 12);
    const GravityParams p = params(0.1, 1);
    Accelerations acc;
    Jerks jerk;
    eh::compute_acceleration_and_jerk(bodies, p, acc, jerk);

    const double h = 1e-5;
    auto shifted = [&](double sign) {
        Bodies b = bodies;
        for (std::size_t i = 0; i < b.size(); ++i) {
            b.set_position(i, bodies.position(i) + sign * h * bodies.velocity(i));
        }
        Accelerations a;
        eh::compute_accelerations(b, p, a);
        return a;
    };
    const Accelerations plus = shifted(+1.0);
    const Accelerations minus = shifted(-1.0);

    double num = 0.0;
    double den = 0.0;
    for (std::size_t i = 0; i < bodies.size(); ++i) {
        const Vec3 fd = (plus[i] - minus[i]) / (2.0 * h);
        num += eh::norm2(fd - jerk[i]);
        den += eh::norm2(jerk[i]);
    }
    CHECK(std::sqrt(num / den) < 1e-7);
}

TEST_CASE("Jerk of a circular two-body orbit matches the analytic value", "[jerk]") {
    // r . v = 0 on a circular orbit, so j_1 = G m_2 v_rel / r^3 with v_rel = v_2 - v_1.
    eh::testing::TwoBodyCircular sys(1000.0, 1.0, 1.0);
    Accelerations acc;
    Jerks jerk;
    eh::compute_acceleration_and_jerk(sys.bodies, params(0.0), acc, jerk);

    const Vec3 v_rel = sys.bodies.velocity(1) - sys.bodies.velocity(0);
    const Vec3 expected1 = 1.0 * v_rel;      // G m_2 / r^3, r = 1
    const Vec3 expected2 = -1000.0 * v_rel;  // G m_1 / r^3 with the opposite relative velocity
    CHECK(eh::norm(jerk[0] - expected1) < 1e-12 * eh::norm(expected1));
    CHECK(eh::norm(jerk[1] - expected2) < 1e-12 * eh::norm(expected2));
}

TEST_CASE("Jerk kernel edge cases and validation", "[jerk][validation]") {
    Accelerations acc;
    Jerks jerk;

    eh::compute_acceleration_and_jerk(Bodies{}, params(0.0), acc, jerk);
    CHECK(acc.size() == 0);
    CHECK(jerk.size() == 0);

    Bodies one;
    one.add(5.0, {1, 2, 3}, {1, 1, 1});
    eh::compute_acceleration_and_jerk(one, params(0.0), acc, jerk);
    CHECK(acc[0] == Vec3{0, 0, 0});
    CHECK(jerk[0] == Vec3{0, 0, 0});

    Bodies coincident;
    coincident.add(1.0, {1, 1, 1}, {0, 0, 0});
    coincident.add(1.0, {1, 1, 1}, {1, 0, 0});
    eh::compute_acceleration_and_jerk(coincident, params(0.0), acc, jerk);
    CHECK(std::isfinite(jerk.ax[0]));

    GravityParams bad = params(-1.0);
    CHECK_THROWS_AS(eh::compute_acceleration_and_jerk(one, bad, acc, jerk), eh::ValidationError);
    bad = params(0.0);
    bad.G = 0.0;
    CHECK_THROWS_AS(eh::compute_acceleration_and_jerk(one, bad, acc, jerk), eh::ValidationError);
}
