#include "physics/gravity.hpp"

#include <cmath>

#include "core/error.hpp"
#include "core/parallel.hpp"

namespace eh {

void compute_accelerations(const Bodies& bodies, const GravityParams& params,
                           Accelerations& out) {
    if (!std::isfinite(params.G) || params.G <= 0.0) {
        throw ValidationError("gravitational constant G must be finite and positive");
    }
    if (!std::isfinite(params.softening) || params.softening < 0.0) {
        throw ValidationError("softening length must be finite and non-negative");
    }

    const std::size_t n = bodies.size();
    [[maybe_unused]] const int nt = effective_threads(params.threads, n);
    out.reset(n);

    const double eps2 = params.softening * params.softening;
    const double* __restrict m = bodies.masses().data();
    const double* __restrict px = bodies.px().data();
    const double* __restrict py = bodies.py().data();
    const double* __restrict pz = bodies.pz().data();

    double* __restrict out_x = out.ax.data();
    double* __restrict out_y = out.ay.data();
    double* __restrict out_z = out.az.data();
    // Signed index: OpenMP 2.0 (MSVC) does not accept unsigned loop variables.
    const auto count = static_cast<std::ptrdiff_t>(n);

#ifdef _OPENMP
#pragma omp parallel for schedule(static) num_threads(nt) if (nt > 1)
#endif
    for (std::ptrdiff_t ii = 0; ii < count; ++ii) {
        const auto i = static_cast<std::size_t>(ii);
        double ax = 0.0;
        double ay = 0.0;
        double az = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i) continue;
            const double dx = px[j] - px[i];
            const double dy = py[j] - py[i];
            const double dz = pz[j] - pz[i];
            const double r2 = dx * dx + dy * dy + dz * dz + eps2;
            if (r2 == 0.0) continue;  // coincident bodies, no softening
            const double inv_r = 1.0 / std::sqrt(r2);
            const double s = m[j] * inv_r * inv_r * inv_r;
            ax += s * dx;
            ay += s * dy;
            az += s * dz;
        }
        out_x[i] = params.G * ax;
        out_y[i] = params.G * ay;
        out_z[i] = params.G * az;
    }
}

void compute_acceleration_and_jerk(const Bodies& bodies, const GravityParams& params,
                                   Accelerations& acc, Accelerations& jerk) {
    if (!std::isfinite(params.G) || params.G <= 0.0) {
        throw ValidationError("gravitational constant G must be finite and positive");
    }
    if (!std::isfinite(params.softening) || params.softening < 0.0) {
        throw ValidationError("softening length must be finite and non-negative");
    }

    const std::size_t n = bodies.size();
    [[maybe_unused]] const int nt = effective_threads(params.threads, n);
    acc.reset(n);
    jerk.reset(n);

    const double eps2 = params.softening * params.softening;
    const double* __restrict m = bodies.masses().data();
    const double* __restrict px = bodies.px().data();
    const double* __restrict py = bodies.py().data();
    const double* __restrict pz = bodies.pz().data();
    const double* __restrict vx = bodies.vx().data();
    const double* __restrict vy = bodies.vy().data();
    const double* __restrict vz = bodies.vz().data();
    double* __restrict a_x = acc.ax.data();
    double* __restrict a_y = acc.ay.data();
    double* __restrict a_z = acc.az.data();
    double* __restrict j_x = jerk.ax.data();
    double* __restrict j_y = jerk.ay.data();
    double* __restrict j_z = jerk.az.data();
    const auto count = static_cast<std::ptrdiff_t>(n);

#ifdef _OPENMP
#pragma omp parallel for schedule(static) num_threads(nt) if (nt > 1)
#endif
    for (std::ptrdiff_t ii = 0; ii < count; ++ii) {
        const auto i = static_cast<std::size_t>(ii);
        double ax = 0.0, ay = 0.0, az = 0.0;
        double jx = 0.0, jy = 0.0, jz = 0.0;
        for (std::size_t j = 0; j < n; ++j) {
            if (j == i) continue;
            const double dx = px[j] - px[i];
            const double dy = py[j] - py[i];
            const double dz = pz[j] - pz[i];
            const double r2 = dx * dx + dy * dy + dz * dz + eps2;
            if (r2 == 0.0) continue;  // coincident bodies, no softening
            const double inv_r = 1.0 / std::sqrt(r2);
            const double inv_r2 = inv_r * inv_r;
            const double s = m[j] * inv_r * inv_r * inv_r;  // same arithmetic as the force kernel
            ax += s * dx;
            ay += s * dy;
            az += s * dz;

            const double dvx = vx[j] - vx[i];
            const double dvy = vy[j] - vy[i];
            const double dvz = vz[j] - vz[i];
            const double alpha = (dx * dvx + dy * dvy + dz * dvz) * inv_r2;
            jx += s * (dvx - 3.0 * alpha * dx);
            jy += s * (dvy - 3.0 * alpha * dy);
            jz += s * (dvz - 3.0 * alpha * dz);
        }
        a_x[i] = params.G * ax;
        a_y[i] = params.G * ay;
        a_z[i] = params.G * az;
        j_x[i] = params.G * jx;
        j_y[i] = params.G * jy;
        j_z[i] = params.G * jz;
    }
}

}  // namespace eh
