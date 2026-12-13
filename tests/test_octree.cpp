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
