#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <limits>

#include "core/vec3.hpp"

using eh::Vec3;
using Catch::Approx;

TEST_CASE("Vec3 arithmetic", "[vec3]") {
    const Vec3 a{1, 2, 3};
    const Vec3 b{4, -5, 6};

    CHECK(a + b == Vec3{5, -3, 9});
    CHECK(a - b == Vec3{-3, 7, -3});
    CHECK(a * 2.0 == Vec3{2, 4, 6});
    CHECK(2.0 * a == Vec3{2, 4, 6});
    CHECK(b / 2.0 == Vec3{2, -2.5, 3});
    CHECK(-a == Vec3{-1, -2, -3});
}

TEST_CASE("Vec3 dot, cross and norm", "[vec3]") {
    const Vec3 x{1, 0, 0};
    const Vec3 y{0, 1, 0};

    CHECK(eh::dot(x, y) == 0.0);
    CHECK(eh::cross(x, y) == Vec3{0, 0, 1});
    CHECK(eh::cross(y, x) == Vec3{0, 0, -1});
    CHECK(eh::norm2(Vec3{3, 4, 0}) == 25.0);
    CHECK(eh::norm(Vec3{3, 4, 0}) == Approx(5.0));
}

TEST_CASE("Vec3 finiteness", "[vec3]") {
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double inf = std::numeric_limits<double>::infinity();

    CHECK(eh::is_finite(Vec3{1, 2, 3}));
    CHECK_FALSE(eh::is_finite(Vec3{nan, 0, 0}));
    CHECK_FALSE(eh::is_finite(Vec3{0, inf, 0}));
    CHECK_FALSE(eh::is_finite(Vec3{0, 0, -inf}));
}
