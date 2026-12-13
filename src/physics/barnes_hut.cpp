#include "physics/barnes_hut.hpp"

#include <cmath>

#include "core/error.hpp"
#include "core/parallel.hpp"

namespace eh {

BarnesHutForce::BarnesHutForce(const GravityParams& gravity, double theta)
    : gravity_(gravity), theta_(theta) {}

void BarnesHutForce::compute(const Bodies& bodies, Accelerations& out) const {
    if (!std::isfinite(gravity_.G) || gravity_.G <= 0.0) {
        throw ValidationError("gravitational constant G must be finite and positive");
    }
    if (!std::isfinite(gravity_.softening) || gravity_.softening < 0.0) {
        throw ValidationError("softening length must be finite and non-negative");
    }
    if (!std::isfinite(theta_) || theta_ < 0.0 || theta_ > 2.0) {
        throw ValidationError("opening angle theta must be in [0, 2]");
    }

    const std::size_t n = bodies.size();
    [[maybe_unused]] const int nt = effective_threads(gravity_.threads, n);
    tree_.build(bodies, nt);
    out.reset(n);
    if (n == 0) return;

    const double eps2 = gravity_.softening * gravity_.softening;
    const double theta2 = theta_ * theta_;
    const double G = gravity_.G;

    const Octree::Node* nodes = tree_.nodes().data();
    const std::size_t node_count = tree_.nodes().size();
    const std::uint32_t* order = tree_.order().data();
    const double* sm = tree_.sorted_mass().data();
    const double* sx = tree_.sorted_x().data();
    const double* sy = tree_.sorted_y().data();
    const double* sz = tree_.sorted_z().data();
    double* out_x = out.ax.data();
    double* out_y = out.ay.data();
    double* out_z = out.az.data();

    // Evaluate in Morton order (neighbouring bodies walk similar paths, which is
    // cache friendly). The result of each body is written by original index.
    // Signed loop index: OpenMP 2.0 (MSVC) does not accept unsigned variables.
    const auto count = static_cast<std::ptrdiff_t>(n);
#ifdef _OPENMP
    // Dynamic chunks balance the load: bodies in dense regions open far more nodes
    // than isolated ones. Each result depends only on its own body, so the
    // schedule cannot change the output.
#pragma omp parallel for schedule(dynamic, 32) num_threads(nt) if (nt > 1)
#endif
    for (std::ptrdiff_t rr = 0; rr < count; ++rr) {
        const auto r = static_cast<std::uint32_t>(rr);
        const double xi = sx[r];
        const double yi = sy[r];
        const double zi = sz[r];
        double ax = 0.0, ay = 0.0, az = 0.0;

        std::size_t k = 0;
        while (k < node_count) {
            const Octree::Node& node = nodes[k];
            const double dx = node.cx - xi;
            const double dy = node.cy - yi;
            const double dz = node.cz - zi;
            const double d2 = dx * dx + dy * dy + dz * dz;
            const bool contains_body = node.first <= r && r < node.last;

            if (!contains_body && node.side * node.side < theta2 * d2) {
                // Far enough: the whole node acts as one point mass.
                const double r2 = d2 + eps2;
                const double inv_r = 1.0 / std::sqrt(r2);
                const double s = node.mass * inv_r * inv_r * inv_r;
                ax += s * dx;
                ay += s * dy;
                az += s * dz;
                k = node.skip;
            } else if (node.skip == k + 1) {
                // Leaf that cannot be approximated: sum its bodies exactly.
                for (std::uint32_t q = node.first; q < node.last; ++q) {
                    if (q == r) continue;
                    const double ex = sx[q] - xi;
                    const double ey = sy[q] - yi;
                    const double ez = sz[q] - zi;
                    const double r2 = ex * ex + ey * ey + ez * ez + eps2;
                    if (r2 == 0.0) continue;  // coincident bodies, no softening
                    const double inv_r = 1.0 / std::sqrt(r2);
                    const double s = sm[q] * inv_r * inv_r * inv_r;
                    ax += s * ex;
                    ay += s * ey;
                    az += s * ez;
                }
                k = node.skip;
            } else {
                ++k;  // open the node: its first child comes next
            }
        }

        const std::uint32_t i = order[r];
        out_x[i] = G * ax;
        out_y[i] = G * ay;
        out_z[i] = G * az;
    }
}

}  // namespace eh
