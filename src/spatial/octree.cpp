#include "spatial/octree.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

#include "core/error.hpp"
#include "core/parallel.hpp"

namespace eh {

namespace {

constexpr int kBits = 21;
constexpr std::uint32_t kCells = 1u << kBits;  // 2^21 cells per axis

/// Spreads the low 21 bits of `x` so that two zero bits separate each bit.
std::uint64_t spread_bits(std::uint64_t x) {
    x &= 0x1fffffULL;
    x = (x | (x << 32)) & 0x1f00000000ffffULL;
    x = (x | (x << 16)) & 0x1f0000ff0000ffULL;
    x = (x | (x << 8)) & 0x100f00f00f00f00fULL;
    x = (x | (x << 4)) & 0x10c30c30c30c30c3ULL;
    x = (x | (x << 2)) & 0x1249249249249249ULL;
    return x;
}

std::uint32_t quantize(double value, double low, double inv_side) {
    const double scaled = (value - low) * inv_side * static_cast<double>(kCells);
    if (!(scaled > 0.0)) return 0;  // also catches NaN
    const double top = static_cast<double>(kCells - 1);
    return static_cast<std::uint32_t>(scaled < top ? scaled : top);
}

/// Start of chunk `c` when splitting `n` items into `chunks` contiguous parts.
std::size_t chunk_begin(std::size_t c, std::size_t chunks, std::size_t n) { return n * c / chunks; }

/// Total order on (key, index): ties are broken by body index, so the sorted
/// order is unique and any correct sorting algorithm gives the same result.
struct ByKeyThenIndex {
    template <class Item>
    bool operator()(const Item& a, const Item& b) const {
        return a.key != b.key ? a.key < b.key : a.index < b.index;
    }
};

}  // namespace

Octree::SortItem* Octree::sort_items(int nt) {
    const std::size_t n = items_.size();
    if (nt <= 1) {
        std::sort(items_.begin(), items_.end(), ByKeyThenIndex{});
        return items_.data();
    }

    // Sort fixed chunks in parallel, then merge neighbouring runs pairwise.
    std::array<std::size_t, kMaxBuildThreads + 1> bounds{};
    for (int c = 0; c <= nt; ++c) bounds[static_cast<std::size_t>(c)] = chunk_begin(static_cast<std::size_t>(c), static_cast<std::size_t>(nt), n);

    SortItem* src = items_.data();
    for_each_logical_thread(nt, [&](int t) {
        const auto k = static_cast<std::size_t>(t);
        std::sort(src + bounds[k], src + bounds[k + 1], ByKeyThenIndex{});
    });

    items_tmp_.resize(n);
    SortItem* dst = items_tmp_.data();
    int runs = nt;
    while (runs > 1) {
        const int next_runs = (runs + 1) / 2;
        for_each_logical_thread(next_runs, [&](int j) {
            const auto a = static_cast<std::size_t>(2 * j);
            const auto runs_u = static_cast<std::size_t>(runs);
            const std::size_t b0 = bounds[a];
            const std::size_t b1 = bounds[std::min(a + 1, runs_u)];
            const std::size_t b2 = bounds[std::min(a + 2, runs_u)];
            if (a + 1 < runs_u) {
                std::merge(src + b0, src + b1, src + b1, src + b2, dst + b0, ByKeyThenIndex{});
            } else {
                std::copy(src + b0, src + b1, dst + b0);  // odd run: carry over
            }
        });
        for (int j = 0; j < next_runs; ++j) {
            bounds[static_cast<std::size_t>(j)] = bounds[static_cast<std::size_t>(2 * j)];
        }
        bounds[static_cast<std::size_t>(next_runs)] = n;
        std::swap(src, dst);
        runs = next_runs;
    }
    return src;
}

void Octree::build(const Bodies& bodies, int threads, std::size_t min_parallel_bodies) {
    const std::size_t n = bodies.size();
    nodes_.clear();
    if (n == 0) {
        items_.clear();
        keys_.clear();
        order_.clear();
        rank_.clear();
        sm_.clear();
        sx_.clear();
        sy_.clear();
        sz_.clear();
        root_side_ = 0.0;
        return;
    }
    if (n > 0xffffffffu) throw ValidationError("too many bodies for the octree");

    const int nt = (threads > 1 && n >= min_parallel_bodies) ? std::min(threads, kMaxBuildThreads) : 1;
    const auto nt_u = static_cast<std::size_t>(nt);

    const double* px = bodies.px().data();
    const double* py = bodies.py().data();
    const double* pz = bodies.pz().data();

    // Bounding cube. Per-thread minima and maxima are combined in thread order;
    // min and max are exact, so the result does not depend on the split.
    constexpr double kInf = std::numeric_limits<double>::infinity();
    std::array<double, 3 * kMaxBuildThreads> part_lo;
    std::array<double, 3 * kMaxBuildThreads> part_hi;
    part_lo.fill(kInf);
    part_hi.fill(-kInf);
    for_each_logical_thread(nt, [&](int t) {
        const auto k = static_cast<std::size_t>(t);
        // Local accumulators: writing the shared arrays inside the loop would make
        // neighbouring threads fight over the same cache line (false sharing).
        double lo0 = kInf, lo1 = kInf, lo2 = kInf;
        double hi0 = -kInf, hi1 = -kInf, hi2 = -kInf;
        for (std::size_t i = chunk_begin(k, nt_u, n); i < chunk_begin(k + 1, nt_u, n); ++i) {
            lo0 = std::min(lo0, px[i]);
            hi0 = std::max(hi0, px[i]);
            lo1 = std::min(lo1, py[i]);
            hi1 = std::max(hi1, py[i]);
            lo2 = std::min(lo2, pz[i]);
            hi2 = std::max(hi2, pz[i]);
        }
        part_lo[3 * k] = lo0;
        part_lo[3 * k + 1] = lo1;
        part_lo[3 * k + 2] = lo2;
        part_hi[3 * k] = hi0;
        part_hi[3 * k + 1] = hi1;
        part_hi[3 * k + 2] = hi2;
    });
    double lo[3] = {kInf, kInf, kInf};
    double hi[3] = {-kInf, -kInf, -kInf};
    for (std::size_t k = 0; k < nt_u; ++k) {
        for (std::size_t a = 0; a < 3; ++a) {
            lo[a] = std::min(lo[a], part_lo[3 * k + a]);
            hi[a] = std::max(hi[a], part_hi[3 * k + a]);
        }
    }
    double side = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
    if (!(side > 0.0)) side = 1.0;  // all bodies coincide
    root_side_ = side;
    const double inv_side = 1.0 / side;

    // Morton key of every body, then sort the bodies by (key, index).
    items_.resize(n);
    for_each_logical_thread(nt, [&](int t) {
        const auto k = static_cast<std::size_t>(t);
        for (std::size_t i = chunk_begin(k, nt_u, n); i < chunk_begin(k + 1, nt_u, n); ++i) {
            items_[i].key = spread_bits(quantize(px[i], lo[0], inv_side)) |
                            (spread_bits(quantize(py[i], lo[1], inv_side)) << 1) |
                            (spread_bits(quantize(pz[i], lo[2], inv_side)) << 2);
            items_[i].index = static_cast<std::uint32_t>(i);
        }
    });
    const SortItem* sorted = sort_items(nt);

    // Rank-indexed copies of keys, masses and positions.
    keys_.resize(n);
    order_.resize(n);
    rank_.resize(n);
    sm_.resize(n);
    sx_.resize(n);
    sy_.resize(n);
    sz_.resize(n);
    for_each_logical_thread(nt, [&](int t) {
        const auto k = static_cast<std::size_t>(t);
        for (std::size_t r = chunk_begin(k, nt_u, n); r < chunk_begin(k + 1, nt_u, n); ++r) {
            const std::uint32_t i = sorted[r].index;
            keys_[r] = sorted[r].key;
            order_[r] = i;
            rank_[i] = static_cast<std::uint32_t>(r);
            sm_[r] = bodies.mass(i);
            sx_[r] = px[i];
            sy_[r] = py[i];
            sz_[r] = pz[i];
        }
    });

    if (nt == 1) {
        // Grow with headroom so later builds with slightly more nodes do not
        // reallocate (spec 002 N3).
        if (nodes_.capacity() < 2 * n + 16) nodes_.reserve(4 * n + 64);
        build_node(nodes_, 0, static_cast<std::uint32_t>(n), 0);
    } else {
        build_parallel(nt);
    }
}

int Octree::split_runs(std::uint32_t first, std::uint32_t last, int level,
                       std::uint32_t* bounds) const {
    // Bodies are sorted by key, so bodies with the same octant digit are contiguous.
    const int shift = 3 * (kMaxLevel - 1 - level);
    int runs = 0;
    bounds[0] = first;
    std::uint32_t begin = first;
    while (begin < last) {
        const std::uint64_t digit = (keys_[begin] >> shift) & 7u;
        std::uint32_t end = begin + 1;
        while (end < last && ((keys_[end] >> shift) & 7u) == digit) ++end;
        bounds[++runs] = end;
        begin = end;
    }
    return runs;
}

void Octree::finish_leaf(Node& node) const {
    // One body, or several with identical quantized positions.
    double mass = 0.0;
    double mx = 0.0, my = 0.0, mz = 0.0;
    double sx = 0.0, sy = 0.0, sz = 0.0;
    for (std::uint32_t r = node.first; r < node.last; ++r) {
        mass += sm_[r];
        mx += sm_[r] * sx_[r];
        my += sm_[r] * sy_[r];
        mz += sm_[r] * sz_[r];
        sx += sx_[r];
        sy += sy_[r];
        sz += sz_[r];
    }
    const auto count = static_cast<double>(node.last - node.first);
    node.mass = mass;
    // A massless leaf has no centre of mass: fall back to the mean position.
    node.cx = mass > 0.0 ? mx / mass : sx / count;
    node.cy = mass > 0.0 ? my / mass : sy / count;
    node.cz = mass > 0.0 ? mz / mass : sz / count;
}

void Octree::finish_internal(Node* nodes, std::size_t index, std::size_t end) {
    // Children follow the node in preorder; visit them with the skip pointers.
    double mass = 0.0;
    double mx = 0.0, my = 0.0, mz = 0.0;
    double sx = 0.0, sy = 0.0, sz = 0.0;
    std::uint32_t children = 0;
    for (std::size_t c = index + 1; c < end; c = nodes[c].skip) {
        const Node& child = nodes[c];
        mass += child.mass;
        mx += child.mass * child.cx;
        my += child.mass * child.cy;
        mz += child.mass * child.cz;
        sx += child.cx;
        sy += child.cy;
        sz += child.cz;
        ++children;
    }
    Node& node = nodes[index];
    node.mass = mass;
    node.cx = mass > 0.0 ? mx / mass : sx / static_cast<double>(children);
    node.cy = mass > 0.0 ? my / mass : sy / static_cast<double>(children);
    node.cz = mass > 0.0 ? mz / mass : sz / static_cast<double>(children);
    node.skip = static_cast<std::uint32_t>(end);
}

void Octree::build_node(std::vector<Node>& out, std::uint32_t first, std::uint32_t last,
                        int level) const {
    const auto index = static_cast<std::uint32_t>(out.size());
    if (out.size() == out.capacity()) out.reserve(2 * out.capacity() + 64);
    out.emplace_back();
    out[index].first = first;
    out[index].last = last;
    out[index].side = root_side_ / static_cast<double>(1ull << level);

    if (is_leaf_case(first, last, level)) {
        finish_leaf(out[index]);
        out[index].skip = index + 1;
        return;
    }

    std::uint32_t bounds[9];
    const int runs = split_runs(first, last, level, bounds);
    for (int k = 0; k < runs; ++k) build_node(out, bounds[k], bounds[k + 1], level + 1);
    finish_internal(out.data(), index, out.size());
}

void Octree::collect_tasks(std::uint32_t first, std::uint32_t last, int level) {
    if (is_task(first, last, level)) {
        tasks_.push_back({first, last, level, 0});
        return;
    }
    std::uint32_t bounds[9];
    const int runs = split_runs(first, last, level, bounds);
    for (int k = 0; k < runs; ++k) collect_tasks(bounds[k], bounds[k + 1], level + 1);
}

void Octree::layout(std::uint32_t first, std::uint32_t last, int level, std::size_t& cursor,
                    std::size_t& next_task) {
    if (is_task(first, last, level)) {
        tasks_[next_task].offset = cursor;
        cursor += task_nodes_[next_task].size();
        ++next_task;
        return;
    }
    const std::size_t slot = top_.size();
    top_.push_back({first, last, level, cursor++, 0});
    std::uint32_t bounds[9];
    const int runs = split_runs(first, last, level, bounds);
    for (int k = 0; k < runs; ++k) layout(bounds[k], bounds[k + 1], level + 1, cursor, next_task);
    top_[slot].end = cursor;
}

void Octree::build_parallel(int nt) {
    const auto n = static_cast<std::uint32_t>(order_.size());
    tasks_.clear();
    top_.clear();
    if (tasks_.capacity() < 1024) tasks_.reserve(1024);
    if (top_.capacity() < 256) top_.reserve(256);
    if (task_nodes_.capacity() < 1024) task_nodes_.reserve(1024);

    // 1. Split the top levels into independent subtree tasks.
    collect_tasks(0, n, 0);
    const std::size_t task_count = tasks_.size();
    if (task_nodes_.size() < task_count) task_nodes_.resize(task_count);

    // 2. Build every subtree into its own buffer. Each task only reads shared
    // data and writes its own buffer, so the schedule cannot change the result.
    const auto count = static_cast<std::ptrdiff_t>(task_count);
#ifdef _OPENMP
#pragma omp parallel for schedule(dynamic, 1) num_threads(nt)
#endif
    for (std::ptrdiff_t t = 0; t < count; ++t) {
        std::vector<Node>& buffer = task_nodes_[static_cast<std::size_t>(t)];
        const Task& task = tasks_[static_cast<std::size_t>(t)];
        buffer.clear();
        build_node(buffer, task.first, task.last, task.level);
    }
#ifndef _OPENMP
    (void)nt;
#endif

    // 3. Lay the nodes out in preorder: top nodes and subtrees in final order.
    std::size_t cursor = 0;
    std::size_t next_task = 0;
    layout(0, n, 0, cursor, next_task);
    if (nodes_.capacity() < cursor) nodes_.reserve(cursor + cursor / 4 + 64);
    nodes_.resize(cursor);

    // 4. Copy the subtrees into place, shifting their skip pointers.
#ifdef _OPENMP
#pragma omp parallel for schedule(dynamic, 1) num_threads(nt)
#endif
    for (std::ptrdiff_t t = 0; t < count; ++t) {
        const auto k = static_cast<std::size_t>(t);
        const std::vector<Node>& buffer = task_nodes_[k];
        const std::size_t offset = tasks_[k].offset;
        Node* dst = nodes_.data() + offset;
        for (std::size_t i = 0; i < buffer.size(); ++i) {
            dst[i] = buffer[i];
            dst[i].skip += static_cast<std::uint32_t>(offset);
        }
    }

    // 5. Finish the top nodes children-first (reverse preorder), with the same
    // arithmetic as the serial build.
    for (std::size_t k = top_.size(); k-- > 0;) {
        const TopNode& top = top_[k];
        Node& node = nodes_[top.index];
        node.first = top.first;
        node.last = top.last;
        node.side = root_side_ / static_cast<double>(1ull << top.level);
        finish_internal(nodes_.data(), top.index, top.end);
    }
}

}  // namespace eh
