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

TEST_CASE("Bodies assigns sequential stable ids", "[bodies][ids]") {
    Bodies b;
    for (int i = 0; i < 5; ++i) b.add(1.0, {double(i), 0, 0}, {});

    REQUIRE(b.size() == 5);
    for (std::uint32_t i = 0; i < 5; ++i) {
        CHECK(b.id(i) == i);
        CHECK(b.ids()[i] == i);
    }

    // Mutating a body or copying the container never changes ids.
    b.set_position(2, {9, 9, 9});
    const Bodies copy = b;
    CHECK(copy.id(2) == 2);
    CHECK(b.id(2) == 2);
}

TEST_CASE("A rejected body does not consume an id", "[bodies][ids]") {
    Bodies b;
    b.add(1.0, {}, {});
    CHECK_THROWS_AS(b.add(-1.0, {}, {}), ValidationError);
    b.add(1.0, {}, {});
    CHECK(b.id(1) == 1);
}

TEST_CASE("Bodies radius defaults to a point mass", "[bodies][radius]") {
    Bodies b;
    b.add(1.0, {}, {});
    b.add(2.0, {1, 0, 0}, {}, 0.25);

    CHECK(b.radius(0) == 0.0);
    CHECK(b.radius(1) == 0.25);
    CHECK(b.radii().size() == 2);
    CHECK_NOTHROW(b.validate());
}

TEST_CASE("Bodies rejects an invalid radius", "[bodies][radius][validation]") {
    Bodies b;
    CHECK_THROWS_AS(b.add(1.0, {}, {}, -0.1), ValidationError);
    CHECK_THROWS_AS(b.add(1.0, {}, {}, kNan), ValidationError);
    CHECK_THROWS_AS(b.add(1.0, {}, {}, kInf), ValidationError);
    CHECK(b.empty());
    CHECK(b.radii().empty());

    b.add(1.0, {}, {}, 0.5);
    b.radii()[0] = -1.0;  // corrupted state is caught by validate()
    CHECK_THROWS_AS(b.validate(), ValidationError);
}

TEST_CASE("Bodies::reserve covers every array", "[bodies]") {
    Bodies b;
    b.reserve(100);
    CHECK(b.masses().capacity() >= 100);
    CHECK(b.radii().capacity() >= 100);
    CHECK(b.ids().capacity() >= 100);
    CHECK(b.px().capacity() >= 100);
    CHECK(b.vz().capacity() >= 100);
}
