#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "core/bodies.hpp"

namespace eh {

/// Octree over the bodies, built from Morton-sorted positions (spec 002 R2,
/// ADR 0007).
///
/// Positions are quantized inside the bounding cube to 21 bits per axis and
/// interleaved into a 63-bit Morton (Z-order) key. Bodies are sorted by
/// (key, index), and the tree is derived from the sorted keys, so its shape
/// depends only on the positions and never on thread count or insertion
/// order.
///
/// Nodes are stored in one flat array in depth-first preorder. A node's first
/// child is the next array entry and `skip` is the index just past its whole
/// subtree, which allows traversal without a stack.
///
/// A leaf holds one body, or several when their quantized positions are
/// identical (the depth limit): identical positions therefore never recurse
/// without bound.
///
/// All buffers are reused between builds, so a build allocates nothing once
/// the capacity has been reached.
class Octree {
public:
    struct Node {
        double mass = 0.0;
        double cx = 0.0, cy = 0.0, cz = 0.0;  ///< Centre of mass.
        double side = 0.0;                    ///< Side length of the node's cell.
        std::uint32_t first = 0;              ///< Range [first, last) of ranks in Morton order.
        std::uint32_t last = 0;
        std::uint32_t skip = 0;  ///< Index of the first node after this subtree.
    };

    /// Deepest level: a node at this level has no children.
    static constexpr int kMaxLevel = 21;

    /// Systems smaller than this are built serially: below roughly this size the
    /// cost of starting threads and copying subtrees outweighs the gain (measured
    /// break-even near 20,000 bodies with 4 threads).
    static constexpr std::size_t kParallelBuildMin = 32768;

    /// Rebuilds the tree with `threads` logical threads. An empty `bodies` gives
    /// an empty tree. Systems with fewer than `min_parallel_bodies` bodies are
    /// built serially (tests lower it to exercise the parallel path on small
    /// inputs). The result is identical for any thread count.
    void build(const Bodies& bodies, int threads = 1,
               std::size_t min_parallel_bodies = kParallelBuildMin);

    bool empty() const { return nodes_.empty(); }
    const std::vector<Node>& nodes() const { return nodes_; }
    bool is_leaf(std::size_t node) const { return nodes_[node].skip == node + 1; }

    /// order()[r] is the index in `bodies` of the body with Morton rank r.
    const std::vector<std::uint32_t>& order() const { return order_; }
    /// rank()[i] is the Morton rank of body i; the inverse of order().
    const std::vector<std::uint32_t>& rank() const { return rank_; }

    /// Mass and position of the bodies in Morton order (rank-indexed copies).
    const std::vector<double>& sorted_mass() const { return sm_; }
    const std::vector<double>& sorted_x() const { return sx_; }
    const std::vector<double>& sorted_y() const { return sy_; }
    const std::vector<double>& sorted_z() const { return sz_; }

    /// Side of the root cell (the bounding cube).
    double root_side() const { return root_side_; }

private:
    struct SortItem {
        std::uint64_t key;
        std::uint32_t index;
    };
    /// A subtree built independently (and in parallel) below the top levels.
    struct Task {
        std::uint32_t first, last;
        int level;
        std::size_t offset;  // position of its first node in the final array
    };
    /// A node of the top levels, assembled after the tasks are built.
    struct TopNode {
        std::uint32_t first, last;
        int level;
        std::size_t index, end;
    };

    /// Levels above this are built serially; the subtrees at this level are the
    /// parallel tasks (at most 8^3 = 512).
    static constexpr int kTaskLevel = 3;
    static constexpr int kMaxBuildThreads = 64;

    static bool is_task(std::uint32_t first, std::uint32_t last, int level) {
        return last - first == 1 || level >= kTaskLevel;
    }
    static bool is_leaf_case(std::uint32_t first, std::uint32_t last, int level) {
        return last - first == 1 || level == kMaxLevel;
    }

    SortItem* sort_items(int threads);
    int split_runs(std::uint32_t first, std::uint32_t last, int level, std::uint32_t* bounds) const;
    void build_node(std::vector<Node>& out, std::uint32_t first, std::uint32_t last, int level) const;
    void finish_leaf(Node& node) const;
    static void finish_internal(Node* nodes, std::size_t index, std::size_t end);
    void build_parallel(int threads);
    void collect_tasks(std::uint32_t first, std::uint32_t last, int level);
    void layout(std::uint32_t first, std::uint32_t last, int level, std::size_t& cursor,
                std::size_t& next_task);

    std::vector<Node> nodes_;
    std::vector<SortItem> items_, items_tmp_;
    std::vector<std::uint64_t> keys_;  // Morton key by rank
    std::vector<std::uint32_t> order_;
    std::vector<std::uint32_t> rank_;
    std::vector<double> sm_, sx_, sy_, sz_;
    std::vector<Task> tasks_;
    std::vector<TopNode> top_;
    std::vector<std::vector<Node>> task_nodes_;
    double root_side_ = 0.0;
};

}  // namespace eh
