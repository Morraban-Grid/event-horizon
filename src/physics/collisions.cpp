#include "physics/collisions.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/error.hpp"
#include "core/parallel.hpp"
#include "physics/diagnostics.hpp"
#include "physics/post_newtonian.hpp"

namespace eh {

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

struct ByIds {
    const std::vector<std::uint32_t>* ids;
    bool operator()(const CollisionPair& x, const CollisionPair& y) const {
        const auto& id = *ids;
        return id[x.a] != id[y.a] ? id[x.a] < id[y.a] : id[x.b] < id[y.b];
    }
};

bool any_collidable(const Bodies& bodies) {
    for (double r : bodies.radii()) {
        if (r > 0.0) return true;
    }
    return false;
}

}  // namespace

// ---------------------------------------------------------------------------
// Detection
// ---------------------------------------------------------------------------

const std::vector<CollisionPair>& CollisionDetector::detect(const Bodies& bodies,
                                                            CollisionMethod method, int threads) {
    pairs_.clear();
    const int nt = effective_threads(threads, bodies.size());
    if (bodies.size() < 2 || !any_collidable(bodies)) return pairs_;

    if (buffers_.size() < static_cast<std::size_t>(nt)) buffers_.resize(static_cast<std::size_t>(nt));
    for (int t = 0; t < nt; ++t) buffers_[static_cast<std::size_t>(t)].clear();

    if (method == CollisionMethod::Direct) {
        detect_direct(bodies, nt);
    } else {
        detect_tree(bodies, nt);
    }
    gather(bodies, nt);
    return pairs_;
}

void CollisionDetector::gather(const Bodies& bodies, int nt) {
    // Concatenate in thread order, then sort by the unique key (id_a, id_b): the
    // outcome cannot depend on how the work was split.
    for (int t = 0; t < nt; ++t) {
        const auto& buffer = buffers_[static_cast<std::size_t>(t)];
        pairs_.insert(pairs_.end(), buffer.begin(), buffer.end());
    }
    std::sort(pairs_.begin(), pairs_.end(), ByIds{&bodies.ids()});
}

void CollisionDetector::detect_direct(const Bodies& bodies, int nt) {
    const std::size_t n = bodies.size();
    const double* px = bodies.px().data();
    const double* py = bodies.py().data();
    const double* pz = bodies.pz().data();
    const double* radius = bodies.radii().data();
    const auto& ids = bodies.ids();
    const auto stride = static_cast<std::size_t>(nt);

    // Rows are dealt out cyclically to balance the triangular loop.
    for_each_logical_thread(nt, [&](int t) {
        auto& out = buffers_[static_cast<std::size_t>(t)];
        for (std::size_t i = static_cast<std::size_t>(t); i < n; i += stride) {
            if (!(radius[i] > 0.0)) continue;
            for (std::size_t j = i + 1; j < n; ++j) {
                if (!(radius[j] > 0.0)) continue;
                const double dx = px[j] - px[i];
                const double dy = py[j] - py[i];
                const double dz = pz[j] - pz[i];
                const double reach = radius[i] + radius[j];
                if (dx * dx + dy * dy + dz * dz < reach * reach) {
                    auto a = static_cast<std::uint32_t>(i);
                    auto b = static_cast<std::uint32_t>(j);
                    if (ids[a] > ids[b]) std::swap(a, b);
                    out.push_back({a, b});
                }
            }
        }
    });
}

void CollisionDetector::detect_tree(const Bodies& bodies, int nt) {
    tree_.build(bodies, nt);
    const auto& nodes = tree_.nodes();
    const std::uint32_t* order = tree_.order().data();
    const double* sx = tree_.sorted_x().data();
    const double* sy = tree_.sorted_y().data();
    const double* sz = tree_.sorted_z().data();
    const double* radius = bodies.radii().data();
    const auto& ids = bodies.ids();

    // Bottom-up (reverse preorder, so children come first): tight box around the
    // collidable bodies of every node, and the largest radius among them.
    extents_.resize(nodes.size());
    for (std::size_t k = nodes.size(); k-- > 0;) {
        Extent& e = extents_[k];
        e.lo[0] = e.lo[1] = e.lo[2] = kInf;
        e.hi[0] = e.hi[1] = e.hi[2] = -kInf;
        e.max_radius = 0.0;
        if (tree_.is_leaf(k)) {
            for (std::uint32_t q = nodes[k].first; q < nodes[k].last; ++q) {
                const double r = radius[order[q]];
                if (!(r > 0.0)) continue;
                e.max_radius = std::max(e.max_radius, r);
                e.lo[0] = std::min(e.lo[0], sx[q]);
                e.hi[0] = std::max(e.hi[0], sx[q]);
                e.lo[1] = std::min(e.lo[1], sy[q]);
                e.hi[1] = std::max(e.hi[1], sy[q]);
                e.lo[2] = std::min(e.lo[2], sz[q]);
                e.hi[2] = std::max(e.hi[2], sz[q]);
            }
        } else {
            for (std::size_t c = k + 1; c < nodes[k].skip; c = nodes[c].skip) {
                const Extent& child = extents_[c];
                e.max_radius = std::max(e.max_radius, child.max_radius);
                for (int a = 0; a < 3; ++a) {
                    e.lo[a] = std::min(e.lo[a], child.lo[a]);
                    e.hi[a] = std::max(e.hi[a], child.hi[a]);
                }
            }
        }
    }

    const std::size_t n = bodies.size();
    const auto stride = static_cast<std::size_t>(nt);
    for_each_logical_thread(nt, [&](int t) {
        auto& out = buffers_[static_cast<std::size_t>(t)];
        for (std::size_t r = static_cast<std::size_t>(t); r < n; r += stride) {
            const std::uint32_t i = order[r];
            const double ri = radius[i];
            if (!(ri > 0.0)) continue;
            const double p[3] = {sx[r], sy[r], sz[r]};

            std::size_t k = 0;
            while (k < nodes.size()) {
                const Extent& e = extents_[k];
                if (!(e.max_radius > 0.0)) {  // nothing collidable below
                    k = nodes[k].skip;
                    continue;
                }
                // Squared distance from the body to the box of the node's bodies.
                double d2 = 0.0;
                for (int a = 0; a < 3; ++a) {
                    const double excess = std::max({e.lo[a] - p[a], p[a] - e.hi[a], 0.0});
                    d2 += excess * excess;
                }
                const double reach = ri + e.max_radius;
                if (d2 >= reach * reach) {  // too far for any body inside to overlap
                    k = nodes[k].skip;
                    continue;
                }
                if (!tree_.is_leaf(k)) {
                    ++k;  // open the node
                    continue;
                }
                for (std::uint32_t q = nodes[k].first; q < nodes[k].last; ++q) {
                    const std::uint32_t j = order[q];
                    if (j <= i || !(radius[j] > 0.0)) continue;  // each pair once, from its lower index
                    const double dx = sx[q] - p[0];
                    const double dy = sy[q] - p[1];
                    const double dz = sz[q] - p[2];
                    const double sum = ri + radius[j];
                    if (dx * dx + dy * dy + dz * dz < sum * sum) {
                        std::uint32_t a = i;
                        std::uint32_t b = j;
                        if (ids[a] > ids[b]) std::swap(a, b);
                        out.push_back({a, b});
                    }
                }
                k = nodes[k].skip;
            }
        }
    });
}

// ---------------------------------------------------------------------------
// Resolution
// ---------------------------------------------------------------------------

CollisionSystem::CollisionSystem(CollisionMethod method, const GravityParams& gravity,
                                 std::optional<double> speed_of_light)
    : method_(method), gravity_(gravity), c_(speed_of_light) {}

std::uint32_t CollisionSystem::find_owner(std::uint32_t i) {
    std::uint32_t root = i;
    while (owner_[root] != root) root = owner_[root];
    while (owner_[i] != root) {  // path compression
        const std::uint32_t next = owner_[i];
        owner_[i] = root;
        i = next;
    }
    return root;
}

double CollisionSystem::merge(Bodies& bodies, std::uint32_t a, std::uint32_t b) {
    // The survivor is the black hole if exactly one body is one, otherwise the more
    // massive body; a tie goes to the smaller id.
    std::uint32_t s = a;
    std::uint32_t x = b;
    const double ma = bodies.mass(a);
    const double mb = bodies.mass(b);
    const bool bh_a = bodies.is_black_hole(a);
    const bool bh_b = bodies.is_black_hole(b);
    if (bh_a != bh_b) {
        if (bh_b) std::swap(s, x);
    } else if (mb > ma || (mb == ma && bodies.id(b) < bodies.id(a))) {
        std::swap(s, x);
    }
    const bool black_hole = bh_a || bh_b;
    if (black_hole && !c_) {
        throw ValidationError("a black hole merge needs the speed of light");
    }

    const double eps2 = gravity_.softening * gravity_.softening;
    const double G = gravity_.G;
    auto potential = [&](double m1, const Vec3& p1, double m2, const Vec3& p2) {
        const double r2 = norm2(p2 - p1) + eps2;
        return r2 == 0.0 ? 0.0 : -G * m1 * m2 / std::sqrt(r2);
    };

    // Energy before: kinetic energy of both, their mutual potential and the
    // potential of each with every other surviving body.
    const double ms = bodies.mass(s);
    const double mx = bodies.mass(x);
    const Vec3 ps = bodies.position(s);
    const Vec3 px = bodies.position(x);
    const Vec3 vs = bodies.velocity(s);
    const Vec3 vx = bodies.velocity(x);

    double before = 0.5 * ms * norm2(vs) + 0.5 * mx * norm2(vx) + potential(ms, ps, mx, px);

    // Merged state: conserves mass, momentum and the centre of mass.
    const double total = ms + mx;
    Vec3 position;
    Vec3 velocity;
    if (total > 0.0) {
        position = (ms * ps + mx * px) / total;
        velocity = (ms * vs + mx * vx) / total;
    } else {  // two massless bodies: no centre of mass, use the plain mean
        position = 0.5 * (ps + px);
        velocity = 0.5 * (vs + vx);
    }
    const double rs = bodies.radius(s);
    const double rx = bodies.radius(x);
    // Ordinary bodies conserve volume; a black hole horizon grows linearly with mass.
    const double radius = black_hole && total > 0.0
                              ? horizon_radius(gravity_.G, total, *c_)
                              : std::cbrt(rs * rs * rs + rx * rx * rx);

    double after = 0.5 * total * norm2(velocity);
    const std::size_t n = bodies.size();
    for (std::size_t k = 0; k < n; ++k) {
        if (k == s || k == x || consumed_[k]) continue;
        const double mk = bodies.mass(k);
        const Vec3 pk = bodies.position(k);
        before += potential(ms, ps, mk, pk) + potential(mx, px, mk, pk);
        after += potential(total, position, mk, pk);
    }

    bodies.masses()[s] = total;
    bodies.set_position(s, position);
    bodies.set_velocity(s, velocity);
    bodies.radii()[s] = radius;
    if (black_hole) bodies.set_kind(s, BodyKind::BlackHole);
    owner_[x] = s;
    consumed_[x] = 1;
    return before - after;
}

double CollisionSystem::post_newtonian_energy(const Bodies& bodies) const {
    // One thread: the parallel potential sum depends on the thread count by round-off.
    GravityParams serial = gravity_;
    serial.threads = 1;
    return compute_post_newtonian_diagnostics(bodies, serial, *c_).pn_energy;
}

MergeReport CollisionSystem::resolve(Bodies& bodies) {
    if (!std::isfinite(gravity_.G) || gravity_.G <= 0.0) {
        throw ValidationError("gravitational constant G must be finite and positive");
    }
    if (!std::isfinite(gravity_.softening) || gravity_.softening < 0.0) {
        throw ValidationError("softening length must be finite and non-negative");
    }

    // Reserve once, so merges never grow these buffers (spec 002 N3).
    if (owner_.capacity() < bodies.size()) owner_.reserve(bodies.size());
    if (consumed_.capacity() < bodies.size()) consumed_.reserve(bodies.size());

    const std::vector<CollisionPair>& pairs =
        detector_.detect(bodies, method_, gravity_.threads);
    MergeReport report;
    if (pairs.empty()) return report;

    const std::size_t n = bodies.size();
    owner_.resize(n);
    for (std::size_t i = 0; i < n; ++i) owner_[i] = static_cast<std::uint32_t>(i);
    consumed_.assign(n, 0);

    // In a 1PN run the per-merge Newtonian differences are replaced by the difference
    // of the 1PN energy of the whole system (spec 003 R12).
    const double pn_before = c_ ? post_newtonian_energy(bodies) : 0.0;

    for (const CollisionPair& pair : pairs) {
        const std::uint32_t a = find_owner(pair.a);
        const std::uint32_t b = find_owner(pair.b);
        if (a == b) continue;
        // Bodies that already merged may no longer overlap (or overlap new partners).
        const double reach = bodies.radius(a) + bodies.radius(b);
        if (!(norm2(bodies.position(b) - bodies.position(a)) < reach * reach)) continue;

        report.lost_energy += merge(bodies, a, b);
        ++report.merges;
    }

    bodies.remove_flagged(consumed_);
    if (c_ && report.merges > 0) report.lost_energy = pn_before - post_newtonian_energy(bodies);
    lost_energy_ += report.lost_energy;
    total_merges_ += report.merges;
    return report;
}

// ---------------------------------------------------------------------------
// Step limiter
// ---------------------------------------------------------------------------

double collision_step_limit(const Bodies& bodies, int threads) {
    const std::size_t n = bodies.size();
    constexpr int kMaxThreads = 256;  // fixed storage: the limiter must not allocate (spec 002 N3)
    const int nt = std::min(effective_threads(threads, n), kMaxThreads);
    if (n < 2 || !any_collidable(bodies)) return kInf;

    const double* px = bodies.px().data();
    const double* py = bodies.py().data();
    const double* pz = bodies.pz().data();
    const double* vx = bodies.vx().data();
    const double* vy = bodies.vy().data();
    const double* vz = bodies.vz().data();
    const double* radius = bodies.radii().data();
    const auto stride = static_cast<std::size_t>(nt);

    // Per-thread minima, combined in thread order. min is exact, so the result is
    // independent of the split.
    double partial[kMaxThreads];
    std::fill(partial, partial + nt, kInf);
    for_each_logical_thread(nt, [&](int t) {
        double best = kInf;
        for (std::size_t i = static_cast<std::size_t>(t); i < n; i += stride) {
            if (!(radius[i] > 0.0)) continue;
            for (std::size_t j = i + 1; j < n; ++j) {
                if (!(radius[j] > 0.0)) continue;
                const double dx = px[j] - px[i];
                const double dy = py[j] - py[i];
                const double dz = pz[j] - pz[i];
                const double d2 = dx * dx + dy * dy + dz * dz;
                const double reach = radius[i] + radius[j];
                if (!(d2 > reach * reach)) continue;  // overlapping: resolved by a merge
                const double d = std::sqrt(d2);
                const double closing =
                    -(dx * (vx[j] - vx[i]) + dy * (vy[j] - vy[i]) + dz * (vz[j] - vz[i])) / d;
                if (!(closing > 0.0)) continue;  // separating or sliding past
                const double gap = d - reach;
                const double allowed = std::max(0.25 * gap, 0.1 * reach);
                best = std::min(best, allowed / closing);
            }
        }
        partial[static_cast<std::size_t>(t)] = best;
    });

    double result = kInf;
    for (int t = 0; t < nt; ++t) result = std::min(result, partial[t]);
    return result;
}

}  // namespace eh
