// Octree structure (spec 002 R2).

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numeric>
#include <vector>

#include "random_helpers.hpp"
#include "spatial/octree.hpp"

using Catch::Approx;
using eh::Bodies;
using eh::Octree;

namespace {

/// Checks every structural invariant of a built tree.
void check_invariants(const Octree& tree, const Bodies& bodies) {
    const auto& nodes = tree.nodes();
    REQUIRE_FALSE(nodes.empty());
    const std::size_t n = bodies.size();

    // Root covers everyone and holds the total mass and centre of mass.
    const auto& root = nodes[0];
    CHECK(root.first == 0);
    CHECK(root.last == n);
    CHECK(root.skip == nodes.size());

    double total = 0.0;
    double mx = 0.0, my = 0.0, mz = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        total += bodies.mass(i);
        mx += bodies.mass(i) * bodies.px()[i];
        my += bodies.mass(i) * bodies.py()[i];
        mz += bodies.mass(i) * bodies.pz()[i];
    }
    CHECK(root.mass == Approx(total).epsilon(1e-12));
    if (total > 0.0) {
        CHECK(root.cx == Approx(mx / total).margin(1e-12));
        CHECK(root.cy == Approx(my / total).margin(1e-12));
        CHECK(root.cz == Approx(mz / total).margin(1e-12));
    }

    // Every body lies in exactly one leaf; children partition their parent.
    std::vector<int> seen(n, 0);
    for (std::size_t k = 0; k < nodes.size(); ++k) {
        const auto& node = nodes[k];
        REQUIRE(node.first < node.last);
        REQUIRE(node.skip > k);
        REQUIRE(node.skip <= nodes.size());
        if (tree.is_leaf(k)) {
            for (std::uint32_t r = node.first; r < node.last; ++r) ++seen[tree.order()[r]];
        } else {
            std::uint32_t expected_first = node.first;
            double child_mass = 0.0;
            for (std::size_t c = k + 1; c < node.skip; c = nodes[c].skip) {
                CHECK(nodes[c].first == expected_first);
                expected_first = nodes[c].last;
                child_mass += nodes[c].mass;
                CHECK(nodes[c].side == Approx(node.side / 2.0));
            }
            CHECK(expected_first == node.last);
            CHECK(child_mass == Approx(node.mass).epsilon(1e-12));
        }
    }
    for (std::size_t i = 0; i < n; ++i) CHECK(seen[i] == 1);

    // order() and rank() are inverse permutations.
    for (std::size_t i = 0; i < n; ++i) CHECK(tree.order()[tree.rank()[i]] == i);
}

}  // namespace

TEST_CASE("An empty system gives an empty tree", "[octree]") {
    Octree tree;
    tree.build(Bodies{});
    CHECK(tree.empty());
    CHECK(tree.order().empty());
}

TEST_CASE("A single body is a single leaf", "[octree]") {
    Bodies b;
    b.add(3.0, {1, 2, 3}, {});
    Octree tree;
    tree.build(b);

    REQUIRE(tree.nodes().size() == 1);
    CHECK(tree.is_leaf(0));
    CHECK(tree.nodes()[0].mass == 3.0);
    CHECK(tree.nodes()[0].cx == 1.0);
}

TEST_CASE("Tree invariants hold for random clusters", "[octree]") {
    for (std::size_t n : {2u, 3u, 17u, 500u, 5000u}) {
        INFO("n = " << n);
        const Bodies bodies = eh::testing::make_cluster(n, 100 + n);
        Octree tree;
        tree.build(bodies);
        check_invariants(tree, bodies);
    }
}

TEST_CASE("Identical positions end in one leaf instead of recursing forever", "[octree]") {
    Bodies b;
    for (int i = 0; i < 100; ++i) b.add(1.0, {5, 5, 5}, {});
    Octree tree;
    tree.build(b);

    check_invariants(tree, b);
    // A single chain of single-child nodes down to the depth limit, then one leaf.
    CHECK(tree.nodes().size() <= static_cast<std::size_t>(Octree::kMaxLevel) + 1);
    const auto& leaf = tree.nodes().back();
    CHECK(leaf.last - leaf.first == 100);
}

TEST_CASE("Mixed coincident and separate bodies", "[octree]") {
    Bodies b;
    for (int i = 0; i < 10; ++i) b.add(1.0, {0, 0, 0}, {});
    for (int i = 0; i < 10; ++i) b.add(2.0, {1, 1, 1}, {});
    b.add(1.0, {0.5, 0.25, 0.75}, {});
    Octree tree;
    tree.build(b);
    check_invariants(tree, b);
}

TEST_CASE("Massless bodies do not produce NaN centres of mass", "[octree]") {
    Bodies b;
    b.add(0.0, {0, 0, 0}, {});
    b.add(0.0, {1, 0, 0}, {});
    b.add(0.0, {0, 1, 0}, {});
    Octree tree;
    tree.build(b);
    for (const auto& node : tree.nodes()) {
        CHECK(std::isfinite(node.cx));
        CHECK(std::isfinite(node.cy));
        CHECK(std::isfinite(node.cz));
        CHECK(node.mass == 0.0);
    }
}

TEST_CASE("The tree depends only on positions, not on body order", "[octree][N1]") {
    Bodies a = eh::testing::make_cluster(300, 5);
    // Same bodies in reverse insertion order.
    Bodies reversed;
    for (std::size_t i = a.size(); i-- > 0;) reversed.add(a.mass(i), a.position(i), a.velocity(i));

    Octree ta;
    Octree tb;
    ta.build(a);
    tb.build(reversed);

    REQUIRE(ta.nodes().size() == tb.nodes().size());
    for (std::size_t k = 0; k < ta.nodes().size(); ++k) {
        CHECK(ta.nodes()[k].first == tb.nodes()[k].first);
        CHECK(ta.nodes()[k].last == tb.nodes()[k].last);
        CHECK(ta.nodes()[k].skip == tb.nodes()[k].skip);
        CHECK(ta.nodes()[k].mass == Approx(tb.nodes()[k].mass).epsilon(1e-12));
    }
}

TEST_CASE("Rebuilding reuses the buffers", "[octree]") {
    Bodies bodies = eh::testing::make_cluster(1000, 2);
    Octree tree;
    tree.build(bodies);
    const auto capacity = tree.nodes().capacity();
    for (int i = 0; i < 5; ++i) {
        bodies.px()[i] += 0.001;
        tree.build(bodies);
    }
    CHECK(tree.nodes().capacity() == capacity);
}

// ---------------------------------------------------------------------------
// Parallel build (spec 002 R4, T11): identical to the serial reference.
// ---------------------------------------------------------------------------

namespace {

void require_identical(const Octree& a, const Octree& b) {
    REQUIRE(a.nodes().size() == b.nodes().size());
    for (std::size_t k = 0; k < a.nodes().size(); ++k) {
        const auto& x = a.nodes()[k];
        const auto& y = b.nodes()[k];
        // Exact equality on purpose: the parallel build must do the same arithmetic.
        REQUIRE(x.mass == y.mass);
        REQUIRE(x.cx == y.cx);
        REQUIRE(x.cy == y.cy);
        REQUIRE(x.cz == y.cz);
        REQUIRE(x.side == y.side);
        REQUIRE(x.first == y.first);
        REQUIRE(x.last == y.last);
        REQUIRE(x.skip == y.skip);
    }
    CHECK(a.order() == b.order());
    CHECK(a.rank() == b.rank());
    CHECK(a.sorted_mass() == b.sorted_mass());
    CHECK(a.sorted_x() == b.sorted_x());
    CHECK(a.sorted_y() == b.sorted_y());
    CHECK(a.sorted_z() == b.sorted_z());
    CHECK(a.root_side() == b.root_side());
}

/// Two dense blobs plus a sparse halo: very uneven subtree sizes.
Bodies clustered(std::size_t n, unsigned long long seed) {
    eh::testing::Lcg rng(seed);
    Bodies b;
    for (std::size_t i = 0; i < n; ++i) {
        const double r = rng.next();
        eh::Vec3 centre = r < 0.45 ? eh::Vec3{0, 0, 0} : r < 0.9 ? eh::Vec3{3, 3, 3} : eh::Vec3{1, 1, 1};
        const double spread = r < 0.9 ? 0.02 : 2.0;
        b.add(0.5 + rng.next(),
              centre + eh::Vec3{(rng.next() - 0.5) * spread, (rng.next() - 0.5) * spread,
                                (rng.next() - 0.5) * spread},
              {});
    }
    return b;
}

}  // namespace

TEST_CASE("The parallel build equals the serial build", "[octree][parallel][N1]") {
    struct Case {
        const char* name;
        Bodies bodies;
    };
    Bodies coincident;
    for (int i = 0; i < 300; ++i) coincident.add(1.0, {2, 2, 2}, {});
    for (int i = 0; i < 50; ++i) coincident.add(1.0, {double(i) * 0.1, 0, 0}, {});
    Bodies massless;
    for (int i = 0; i < 200; ++i) massless.add(0.0, {double(i % 13), double(i % 7), double(i % 5)}, {});
    Bodies line;  // all on one axis: degenerate bounding box
    for (int i = 0; i < 500; ++i) line.add(1.0, {double(i) * 0.01, 0, 0}, {});

    std::vector<Case> cases;
    cases.push_back({"uniform 5000", eh::testing::make_cluster(5000, 1)});
    cases.push_back({"clustered 6000", clustered(6000, 2)});
    cases.push_back({"coincident", coincident});
    cases.push_back({"massless", massless});
    cases.push_back({"line", line});
    cases.push_back({"tiny 2", eh::testing::make_cluster(2, 3)});
    cases.push_back({"tiny 3", eh::testing::make_cluster(3, 3)});
    cases.push_back({"tiny 9", eh::testing::make_cluster(9, 3)});
    {
        Bodies one;
        one.add(1.0, {1, 2, 3}, {});
        cases.push_back({"single body", one});
    }

    for (const auto& c : cases) {
        Octree reference;
        reference.build(c.bodies, 1);
        for (int threads : {2, 3, 4, 8, 64}) {
            INFO(c.name << ", threads = " << threads);
            Octree parallel;
            parallel.build(c.bodies, threads, /*min_parallel_bodies=*/0);
            require_identical(reference, parallel);
            check_invariants(parallel, c.bodies);
        }
    }
}

TEST_CASE("Small systems are built serially by default", "[octree][parallel]") {
    // Below the threshold the thread count is irrelevant; above it the parallel
    // path is used and still matches.
    const Bodies small = eh::testing::make_cluster(Octree::kParallelBuildMin - 1, 6);
    const Bodies large = eh::testing::make_cluster(Octree::kParallelBuildMin + 100, 6);
    for (const Bodies* bodies : {&small, &large}) {
        Octree serial;
        Octree threaded;
        serial.build(*bodies, 1);
        threaded.build(*bodies, 4);
        require_identical(serial, threaded);
    }
}

TEST_CASE("The parallel build is stable across rebuilds and reuses its buffers", "[octree][parallel]") {
    Bodies bodies = clustered(6000, 9);
    Octree tree;
    tree.build(bodies, 4, 0);
    const auto capacity = tree.nodes().capacity();

    for (int i = 0; i < 6; ++i) {
        for (std::size_t b = 0; b < bodies.size(); b += 7) bodies.px()[b] += 1e-4;
        tree.build(bodies, 4, 0);
        Octree reference;
        reference.build(bodies, 1);
        require_identical(reference, tree);
    }
    CHECK(tree.nodes().capacity() == capacity);
}
