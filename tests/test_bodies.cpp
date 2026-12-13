#include <catch2/catch_test_macros.hpp>
#include <limits>

#include "core/bodies.hpp"
#include "core/error.hpp"

using eh::Bodies;
using eh::ValidationError;
using eh::Vec3;

namespace {
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
}  // namespace

TEST_CASE("Bodies stores components and keeps arrays aligned", "[bodies]") {
    Bodies b;
    b.add(1.0, {1, 2, 3}, {4, 5, 6});
    b.add(2.0, {-1, -2, -3}, {-4, -5, -6});

    REQUIRE(b.size() == 2);
    CHECK(b.mass(1) == 2.0);
    CHECK(b.position(0) == Vec3{1, 2, 3});
    CHECK(b.velocity(1) == Vec3{-4, -5, -6});
    CHECK(b.px().size() == 2);
    CHECK(b.vz().size() == 2);

    b.set_position(0, {9, 8, 7});
    b.set_velocity(0, {6, 5, 4});
    CHECK(b.position(0) == Vec3{9, 8, 7});
    CHECK(b.velocity(0) == Vec3{6, 5, 4});
}

TEST_CASE("Bodies rejects invalid input", "[bodies][validation]") {
    Bodies b;

    CHECK_THROWS_AS(b.add(-1.0, {}, {}), ValidationError);
    CHECK_THROWS_AS(b.add(kNan, {}, {}), ValidationError);
    CHECK_THROWS_AS(b.add(kInf, {}, {}), ValidationError);
    CHECK_THROWS_AS(b.add(1.0, {kNan, 0, 0}, {}), ValidationError);
    CHECK_THROWS_AS(b.add(1.0, {}, {0, kInf, 0}), ValidationError);

    // A rejected body must not leave partial state behind.
    CHECK(b.empty());
    CHECK(b.px().empty());
}

TEST_CASE("Bodies allows zero-mass test particles", "[bodies]") {
    Bodies b;
    CHECK_NOTHROW(b.add(0.0, {1, 0, 0}, {0, 1, 0}));
    CHECK_NOTHROW(b.validate());
}

TEST_CASE("Bodies::validate rejects an empty system", "[bodies][validation]") {
    Bodies b;
    CHECK_THROWS_AS(b.validate(), ValidationError);
    b.add(1.0, {}, {});
    CHECK_NOTHROW(b.validate());
}

TEST_CASE("Bodies::validate detects corrupted state", "[bodies][validation]") {
    Bodies b;
    b.add(1.0, {}, {});
    b.px()[0] = kNan;
    CHECK_THROWS_AS(b.validate(), ValidationError);
}
