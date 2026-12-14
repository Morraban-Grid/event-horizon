#include "physics/post_newtonian.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "core/error.hpp"
#include "core/parallel.hpp"
#include "physics/diagnostics.hpp"

namespace eh {

namespace {

void check_gravity(const GravityParams& params) {
    if (!std::isfinite(params.G) || params.G <= 0.0) {
        throw ValidationError("gravitational constant G must be finite and positive");
    }
    if (!std::isfinite(params.softening) || params.softening < 0.0) {
        throw ValidationError("softening length must be finite and non-negative");
    }
}

}  // namespace

PostNewtonianForce::PostNewtonianForce(const GravityParams& params, double c)
    : params_(params), c_(c) {
    if (!std::isfinite(c) || c <= 0.0) {
        throw ValidationError("the speed of light must be finite and positive");
    }
}

void PostNewtonianForce::compute(const Bodies& bodies, Accelerations& out) const {
    check_gravity(params_);

    const std::size_t n = bodies.size();
    [[maybe_unused]] const int nt = effective_threads(params_.threads, n);
    out.reset(n);
    newtonian_.reset(n);
    phi_.assign(n, 0.0);  // no allocation once the capacity is there

    const double G = params_.G;
    const double eps2 = params_.softening * params_.softening;
    const double inv_c2 = 1.0 / (c_ * c_);
    const double* __restrict m = bodies.masses().data();
    const double* __restrict px = bodies.px().data();
    const double* __restrict py = bodies.py().data();
    const double* __restrict pz = bodies.pz().data();
    const double* __restrict vx = bodies.vx().data();
    const double* __restrict vy = bodies.vy().data();
    const double* __restrict vz = bodies.vz().data();
    double* __restrict nx = newtonian_.ax.data();
    double* __restrict ny = newtonian_.ay.data();
    double* __restrict nz = newtonian_.az.data();
    double* __restrict phi = phi_.data();
    double* __restrict ox = out.ax.data();
    double* __restrict oy = out.ay.data();
    double* __restrict oz = out.az.data();
    const auto count = static_cast<std::ptrdiff_t>(n);

    // Pass 1: Newtonian accelerations (same arithmetic as compute_accelerations) and
    // the potentials Phi_i = sum_j G m_j / r_ij.
#ifdef _OPENMP
#pragma omp parallel for schedule(static) num_threads(nt) if (nt > 1)
#endif
    for (std::ptrdiff_t ii = 0; ii < count; ++ii) {
        const auto i = static_cast<std::size_t>(ii);
        double ax = 0.0, ay = 0.0, az = 0.0, pot = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i) continue;
            const double dx = px[j] - px[i];
            const double dy = py[j] - py[i];
            const double dz = pz[j] - pz[i];
            const double r2 = dx * dx + dy * dy + dz * dz + eps2;
            if (r2 == 0.0) continue;
            const double inv_r = 1.0 / std::sqrt(r2);
            const double s = m[j] * inv_r * inv_r * inv_r;
            ax += s * dx;
            ay += s * dy;
            az += s * dz;
            pot += m[j] * inv_r;
        }
        nx[i] = G * ax;
        ny[i] = G * ay;
        nz[i] = G * az;
        phi[i] = G * pot;
    }

    // Pass 2: the 1/c^2 correction. Pass 1 has finished for every body (the parallel
    // region above ends with a barrier), so a_j and Phi_j are available for all j.
#ifdef _OPENMP
#pragma omp parallel for schedule(static) num_threads(nt) if (nt > 1)
#endif
    for (std::ptrdiff_t ii = 0; ii < count; ++ii) {
        const auto i = static_cast<std::size_t>(ii);
        double cx = 0.0, cy = 0.0, cz = 0.0;
        const double vi2 = vx[i] * vx[i] + vy[i] * vy[i] + vz[i] * vz[i];
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i) continue;
            const double dx = px[i] - px[j];  // r_ij = r_i - r_j
            const double dy = py[i] - py[j];
            const double dz = pz[i] - pz[j];
            const double r2 = dx * dx + dy * dy + dz * dz + eps2;
            if (r2 == 0.0) continue;
            const double inv_r = 1.0 / std::sqrt(r2);
            const double nxv = dx * inv_r;
            const double nyv = dy * inv_r;
            const double nzv = dz * inv_r;

            const double vj2 = vx[j] * vx[j] + vy[j] * vy[j] + vz[j] * vz[j];
            const double vivj = vx[i] * vx[j] + vy[i] * vy[j] + vz[i] * vz[j];
            const double n_vj = nxv * vx[j] + nyv * vy[j] + nzv * vz[j];
            const double n_4vi_3vj = nxv * (4.0 * vx[i] - 3.0 * vx[j]) +
                                     nyv * (4.0 * vy[i] - 3.0 * vy[j]) +
                                     nzv * (4.0 * vz[i] - 3.0 * vz[j]);
            const double r_aj = dx * nx[j] + dy * ny[j] + dz * nz[j];  // r_ij . a_j

            const double bracket = -4.0 * phi[i] - phi[j] + vi2 + 2.0 * vj2 - 4.0 * vivj -
                                   1.5 * n_vj * n_vj - 0.5 * r_aj;
            const double inv_r2 = inv_r * inv_r;
            const double radial = -G * m[j] * inv_r2 * bracket;
            const double along = G * m[j] * inv_r2 * n_4vi_3vj;
            const double accel = 3.5 * G * m[j] * inv_r;

            cx += radial * nxv + along * (vx[i] - vx[j]) + accel * nx[j];
            cy += radial * nyv + along * (vy[i] - vy[j]) + accel * ny[j];
            cz += radial * nzv + along * (vz[i] - vz[j]) + accel * nz[j];
        }
        ox[i] = nx[i] + cx * inv_c2;
        oy[i] = ny[i] + cy * inv_c2;
        oz[i] = nz[i] + cz * inv_c2;
    }
}

PostNewtonianTerms compute_post_newtonian_terms(const Bodies& bodies, const GravityParams& params) {
    check_gravity(params);
    const std::size_t n = bodies.size();
    const double G = params.G;
    const double eps2 = params.softening * params.softening;

    PostNewtonianTerms t;
    for (std::size_t a = 0; a < n; ++a) {
        const Vec3 va = bodies.velocity(a);
        const double v2 = norm2(va);
        const double ma = bodies.mass(a);
        double phi = 0.0;
        for (std::size_t b = 0; b < n; ++b) {
            if (b == a) continue;
            const double r2 = norm2(bodies.position(a) - bodies.position(b)) + eps2;
            if (r2 != 0.0) phi += G * bodies.mass(b) / std::sqrt(r2);
        }
        t.energy += 0.375 * ma * v2 * v2 + 0.5 * ma * phi * phi;
        t.momentum += (0.5 * ma * v2) * va;

        for (std::size_t b = a + 1; b < n; ++b) {
            const Vec3 d = bodies.position(a) - bodies.position(b);
            const double r2 = norm2(d) + eps2;
            if (r2 == 0.0) continue;
            const double r = std::sqrt(r2);
            const Vec3 nv = d / r;
            const Vec3 vb = bodies.velocity(b);
            const double gmm = G * ma * bodies.mass(b) / r;
            t.energy += gmm * (1.5 * (v2 + norm2(vb)) - 3.5 * dot(va, vb) -
                               0.5 * dot(nv, va) * dot(nv, vb));
            const Vec3 sum = va + vb;
            t.momentum -= (0.5 * gmm) * (sum + dot(nv, sum) * nv);
        }
    }
    return t;
}

Diagnostics compute_post_newtonian_diagnostics(const Bodies& bodies, const GravityParams& params,
                                               double c) {
    if (!std::isfinite(c) || c <= 0.0) {
        throw ValidationError("the speed of light must be finite and positive");
    }
    Diagnostics d = compute_diagnostics(bodies, params);
    const PostNewtonianTerms t = compute_post_newtonian_terms(bodies, params);
    const double inv_c2 = 1.0 / (c * c);
    d.post_newtonian = true;
    d.pn_energy = d.total_energy + t.energy * inv_c2;
    d.pn_momentum = d.momentum + t.momentum * inv_c2;

    // Validity of the expansion: O(N * B) for B black holes, exact min and max.
    const std::size_t n = bodies.size();
    double max_v2 = 0.0;
    for (std::size_t i = 0; i < n; ++i) max_v2 = std::max(max_v2, norm2(bodies.velocity(i)));
    d.max_v_over_c = std::sqrt(max_v2) / c;
    double min_d2_ratio = std::numeric_limits<double>::infinity();  // (d / r_s)^2
    for (std::size_t h = 0; h < n; ++h) {
        if (!bodies.is_black_hole(h) || !(bodies.radius(h) > 0.0)) continue;
        const double rs2 = bodies.radius(h) * bodies.radius(h);
        for (std::size_t i = 0; i < n; ++i) {
            if (i == h) continue;
            min_d2_ratio = std::min(min_d2_ratio, norm2(bodies.position(i) - bodies.position(h)) / rs2);
        }
    }
    d.min_d_over_rs = std::sqrt(min_d2_ratio);
    return d;
}

double horizon_radius(double G, double mass, double c) {
    if (!(std::isfinite(G) && G > 0.0) || !(std::isfinite(mass) && mass > 0.0) ||
        !(std::isfinite(c) && c > 0.0)) {
        throw ValidationError("horizon radius needs finite positive G, mass and speed of light");
    }
    // 2 G M = p + e and c^2 = q + f exactly (two-product by fma).
    const double p = 2.0 * G * mass;  // the factor 2 is exact; G * mass is rounded once
    const double e = std::fma(2.0 * G, mass, -p);
    const double q = c * c;
    const double f = std::fma(c, c, -q);
    const double r = p / q;
    // r (q + f) = p + e  =>  correction = (p + e - r q - r f) / q, with p - r q exact by fma.
    const double rem = std::fma(-r, q, p) + e - r * f;
    return r + rem / q;
}

}  // namespace eh
