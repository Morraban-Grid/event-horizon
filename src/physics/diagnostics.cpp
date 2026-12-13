#include "physics/diagnostics.hpp"

#include <array>
#include <cmath>
#include <vector>

#include "core/parallel.hpp"

namespace eh {

namespace {

/// Potential energy via a parallel O(N^2) pair sum.
///
/// Rows are dealt out cyclically to logical threads (balances the triangular
/// loop). Each logical thread accumulates its own partial sum, and the
/// partials are added in thread-index order, so the result is bitwise
/// reproducible for a fixed thread count. It may differ across thread counts
/// by floating-point round-off only (spec 001, N1).
double potential_energy(const Bodies& bodies, const GravityParams& params) {
    const std::size_t n = bodies.size();
    const int nt = effective_threads(params.threads, n);
    const double eps2 = params.softening * params.softening;
    const double* m = bodies.masses().data();
    const double* px = bodies.px().data();
    const double* py = bodies.py().data();
    const double* pz = bodies.pz().data();

    // Partial sums live on the stack for any realistic thread count, so a
    // diagnostics call does not allocate (spec 001, N4).
    constexpr std::size_t kInlineThreads = 64;
    std::array<double, kInlineThreads> inline_partial{};
    std::vector<double> heap_partial;
    double* partial = inline_partial.data();
    if (static_cast<std::size_t>(nt) > kInlineThreads) {
        heap_partial.assign(static_cast<std::size_t>(nt), 0.0);
        partial = heap_partial.data();
    }
    for_each_logical_thread(nt, [&](int t) {
        double u = 0.0;
        for (std::size_t i = static_cast<std::size_t>(t); i < n; i += static_cast<std::size_t>(nt)) {
            double row = 0.0;
            for (std::size_t j = i + 1; j < n; ++j) {
                const double dx = px[j] - px[i];
                const double dy = py[j] - py[i];
                const double dz = pz[j] - pz[i];
                const double r2 = dx * dx + dy * dy + dz * dz + eps2;
                if (r2 == 0.0) continue;
                row += m[j] / std::sqrt(r2);
            }
            u += m[i] * row;
        }
        partial[static_cast<std::size_t>(t)] = u;
    });

    double total = 0.0;
    for (int t = 0; t < nt; ++t) total += partial[t];
    return -params.G * total;
}

}  // namespace

Diagnostics compute_diagnostics(const Bodies& bodies, const GravityParams& params) {
    Diagnostics d;
    const std::size_t n = bodies.size();

    for (std::size_t i = 0; i < n; ++i) {
        const double m = bodies.mass(i);
        const Vec3 v = bodies.velocity(i);
        d.kinetic_energy += 0.5 * m * norm2(v);
        d.momentum += m * v;
        d.angular_momentum += m * cross(bodies.position(i), v);
    }

    d.potential_energy = potential_energy(bodies, params);
    d.total_energy = d.kinetic_energy + d.potential_energy;
    return d;
}

double relative_energy_drift(double initial_energy, double current_energy) {
    const double diff = std::abs(current_energy - initial_energy);
    return initial_energy == 0.0 ? diff : diff / std::abs(initial_energy);
}

}  // namespace eh
