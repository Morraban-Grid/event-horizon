#include "spatial/octree.hpp"

#include <algorithm>
#include <cmath>

#include "core/error.hpp"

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

}  // namespace

void Octree::build(const Bodies& bodies) {
    const std::size_t n = bodies.size();
    nodes_.clear();
    if (n == 0) {
        body_keys_.clear();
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

    const double* px = bodies.px().data();
    const double* py = bodies.py().data();
    const double* pz = bodies.pz().data();

    // Bounding cube.
    double lo[3] = {px[0], py[0], pz[0]};
    double hi[3] = {px[0], py[0], pz[0]};
    for (std::size_t i = 1; i < n; ++i) {
        lo[0] = std::min(lo[0], px[i]);
        hi[0] = std::max(hi[0], px[i]);
        lo[1] = std::min(lo[1], py[i]);
        hi[1] = std::max(hi[1], py[i]);
        lo[2] = std::min(lo[2], pz[i]);
        hi[2] = std::max(hi[2], pz[i]);
    }
    double side = std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
    if (!(side > 0.0)) side = 1.0;  // all bodies coincide
    root_side_ = side;
    const double inv_side = 1.0 / side;

    // Morton key of every body, then sort the bodies by (key, index).
    body_keys_.resize(n);
    order_.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        body_keys_[i] = spread_bits(quantize(px[i], lo[0], inv_side)) |
                        (spread_bits(quantize(py[i], lo[1], inv_side)) << 1) |
                        (spread_bits(quantize(pz[i], lo[2], inv_side)) << 2);
        order_[i] = static_cast<std::uint32_t>(i);
    }
    const std::uint64_t* body_key = body_keys_.data();
    std::sort(order_.begin(), order_.end(), [body_key](std::uint32_t a, std::uint32_t b) {
        return body_key[a] != body_key[b] ? body_key[a] < body_key[b] : a < b;
    });

    // Rank-indexed copies of keys, masses and positions.
    keys_.resize(n);
    rank_.resize(n);
    sm_.resize(n);
    sx_.resize(n);
    sy_.resize(n);
    sz_.resize(n);
    for (std::size_t r = 0; r < n; ++r) {
        const std::uint32_t i = order_[r];
        keys_[r] = body_keys_[i];
        rank_[i] = static_cast<std::uint32_t>(r);
        sm_[r] = bodies.mass(i);
        sx_[r] = px[i];
        sy_[r] = py[i];
        sz_[r] = pz[i];
    }

    // Grow with headroom so later builds with slightly more nodes do not
    // reallocate (spec 002 N3).
    if (nodes_.capacity() < 2 * n + 16) nodes_.reserve(4 * n + 64);
    build_node(0, static_cast<std::uint32_t>(n), 0);
}

std::uint32_t Octree::build_node(std::uint32_t first, std::uint32_t last, int level) {
    const auto index = static_cast<std::uint32_t>(nodes_.size());
    if (nodes_.size() == nodes_.capacity()) nodes_.reserve(2 * nodes_.capacity() + 64);
    nodes_.emplace_back();
    nodes_[index].first = first;
    nodes_[index].last = last;
    nodes_[index].side = root_side_ / static_cast<double>(1ull << level);

    double mass = 0.0;
    double mx = 0.0, my = 0.0, mz = 0.0;

    if (last - first == 1 || level == kMaxLevel) {
        // Leaf: one body, or several with identical quantized positions.
        double sx = 0.0, sy = 0.0, sz = 0.0;
        for (std::uint32_t r = first; r < last; ++r) {
            mass += sm_[r];
            mx += sm_[r] * sx_[r];
            my += sm_[r] * sy_[r];
            mz += sm_[r] * sz_[r];
            sx += sx_[r];
            sy += sy_[r];
            sz += sz_[r];
        }
        const auto count = static_cast<double>(last - first);
        Node& node = nodes_[index];
        node.mass = mass;
        // A massless leaf has no centre of mass: fall back to the mean position.
        node.cx = mass > 0.0 ? mx / mass : sx / count;
        node.cy = mass > 0.0 ? my / mass : sy / count;
        node.cz = mass > 0.0 ? mz / mass : sz / count;
        node.skip = index + 1;
        return index + 1;
    }

    // Internal node: split the sorted range into runs with the same octant digit.
    // Bodies are sorted by key, so equal digits are contiguous.
    const int shift = 3 * (kMaxLevel - 1 - level);
    double sx = 0.0, sy = 0.0, sz = 0.0;
    std::uint32_t run_begin = first;
    while (run_begin < last) {
        const std::uint64_t digit = (keys_[run_begin] >> shift) & 7u;
        std::uint32_t run_end = run_begin + 1;
        while (run_end < last && ((keys_[run_end] >> shift) & 7u) == digit) ++run_end;

        const std::uint32_t child = static_cast<std::uint32_t>(nodes_.size());
        build_node(run_begin, run_end, level + 1);
        const Node& c = nodes_[child];
        mass += c.mass;
        mx += c.mass * c.cx;
        my += c.mass * c.cy;
        mz += c.mass * c.cz;
        sx += c.cx;
        sy += c.cy;
        sz += c.cz;
        run_begin = run_end;
    }

    // Number of children, to average the massless case.
    std::uint32_t children = 0;
    for (std::uint32_t c = index + 1; c < nodes_.size(); c = nodes_[c].skip) ++children;

    Node& node = nodes_[index];
    node.mass = mass;
    node.cx = mass > 0.0 ? mx / mass : sx / static_cast<double>(children);
    node.cy = mass > 0.0 ? my / mass : sy / static_cast<double>(children);
    node.cz = mass > 0.0 ? mz / mass : sz / static_cast<double>(children);
    node.skip = static_cast<std::uint32_t>(nodes_.size());
    return node.skip;
}

}  // namespace eh
