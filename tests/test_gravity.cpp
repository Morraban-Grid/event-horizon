#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <limits>

#include "core/error.hpp"
#include "physics/gravity.hpp"

using Catch::Approx;
using eh::Accelerations;
using eh::Bodies;
using eh::GravityParams;
using eh::ValidationError;
using eh::Vec3;

namespace {

// Deterministic pseudo-random generator so tests do not depend on <random>
// implementation details across platforms.
struct Lcg {
    unsigned long long state = 12345;
    double next() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state >> 11) / 9007199254740992.0;  // [0, 1)
    }
};

}  // namespace

TEST_CASE("Two-body acceleration matches the analytic value", "[gravity]") {
    Bodies b;
    b.add(2.0, {0, 0, 0}, {});
    b.add(3.0, {2, 0, 0}, {});

    Accelerations acc;
    eh::compute_accelerations(b, GravityParams{}, acc);

    // a_1 = G m_2 / d^2 toward body 2, a_2 = G m_1 / d^2 toward body 1.
    REQUIRE(acc.size() == 2);
    CHECK(acc[0].x == Approx(3.0 / 4.0));
    CHECK(acc[0].y == 0.0);
    CHECK(acc[0].z == 0.0);
    CHECK(acc[1].x == Approx(-2.0 / 4.0));
}

TEST_CASE("Acceleration works in 3D and scales with G", "[gravity]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(5.0, {1, 2, 2}, {});  // distance 3

    GravityParams p;
    p.G = 4.0;
    Accelerations acc;
    eh::compute_accelerations(b, p, acc);

    const double expected = 4.0 * 5.0 / 9.0;  // magnitude
    CHECK(eh::norm(acc[0]) == Approx(expected));
    CHECK(acc[0].x == Approx(expected * 1.0 / 3.0));
    CHECK(acc[0].y == Approx(expected * 2.0 / 3.0));
    CHECK(acc[0].z == Approx(expected * 2.0 / 3.0));
}

TEST_CASE("Plummer softening reduces the force", "[gravity]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(3.0, {2, 0, 0}, {});

    GravityParams p;
    p.softening = 1.0;
    Accelerations acc;
    eh::compute_accelerations(b, p, acc);

    // a = m d / (d^2 + eps^2)^(3/2) = 3 * 2 / 5^(3/2)
    CHECK(acc[0].x == Approx(6.0 / std::pow(5.0, 1.5)));
    CHECK(acc[0].x < 3.0 / 4.0);
}

TEST_CASE("Softening keeps coincident bodies finite", "[gravity]") {
    Bodies b;
    b.add(1.0, {1, 1, 1}, {});
    b.add(1.0, {1, 1, 1}, {});

    GravityParams p;
    p.softening = 0.1;
    Accelerations acc;
    eh::compute_accelerations(b, p, acc);
    CHECK(acc[0] == Vec3{0, 0, 0});

    // Without softening the singular pair is skipped, never NaN.
    eh::compute_accelerations(b, GravityParams{}, acc);
    CHECK(std::isfinite(acc.ax[0]));
    CHECK(acc[0] == Vec3{0, 0, 0});
}

TEST_CASE("A single body feels no force", "[gravity]") {
    Bodies b;
    b.add(10.0, {1, 2, 3}, {});
    Accelerations acc;
    eh::compute_accelerations(b, GravityParams{}, acc);
    REQUIRE(acc.size() == 1);
    CHECK(acc[0] == Vec3{0, 0, 0});
}

TEST_CASE("Zero-mass particles feel gravity but exert none", "[gravity]") {
    Bodies b;
    b.add(4.0, {0, 0, 0}, {});
    b.add(0.0, {2, 0, 0}, {});

    Accelerations acc;
    eh::compute_accelerations(b, GravityParams{}, acc);
    CHECK(acc[0] == Vec3{0, 0, 0});
    CHECK(acc[1].x == Approx(-4.0 / 4.0));
}

TEST_CASE("Newton's third law holds for a random system", "[gravity]") {
    Lcg rng;
    Bodies b;
    for (int i = 0; i < 50; ++i) {
        b.add(0.5 + rng.next(), {rng.next() * 10, rng.next() * 10, rng.next() * 10}, {});
    }

    GravityParams p;
    p.softening = 0.05;
    Accelerations acc;
    eh::compute_accelerations(b, p, acc);

    // Sum of m_i a_i must vanish (internal forces cancel pairwise).
    Vec3 total;
    double scale = 0.0;
    for (std::size_t i = 0; i < b.size(); ++i) {
        total += b.mass(i) * acc[i];
        scale += b.mass(i) * eh::norm(acc[i]);
    }
    CHECK(eh::norm(total) < 1e-12 * scale);
}

TEST_CASE("Invalid gravity parameters are rejected", "[gravity][validation]") {
    Bodies b;
    b.add(1.0, {}, {});
    Accelerations acc;
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();

    GravityParams p;
    p.softening = -0.1;
    CHECK_THROWS_AS(eh::compute_accelerations(b, p, acc), ValidationError);
    p.softening = nan;
    CHECK_THROWS_AS(eh::compute_accelerations(b, p, acc), ValidationError);

    p = GravityParams{};
    p.G = 0.0;
    CHECK_THROWS_AS(eh::compute_accelerations(b, p, acc), ValidationError);
    p.G = nan;
    CHECK_THROWS_AS(eh::compute_accelerations(b, p, acc), ValidationError);
}

TEST_CASE("Output buffer is resized to the body count", "[gravity]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(1.0, {1, 0, 0}, {});
    b.add(1.0, {0, 1, 0}, {});

    Accelerations acc;
    acc.reset(10);
    eh::compute_accelerations(b, GravityParams{}, acc);
    CHECK(acc.size() == 3);
}
