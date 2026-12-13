#include "physics/gravity.hpp"

#include <cmath>

#include "core/error.hpp"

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
    out.reset(n);

    const double eps2 = params.softening * params.softening;
    const double* __restrict m = bodies.masses().data();
    const double* __restrict px = bodies.px().data();
    const double* __restrict py = bodies.py().data();
    const double* __restrict pz = bodies.pz().data();

    for (std::size_t i = 0; i < n; ++i) {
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
        out.ax[i] = params.G * ax;
        out.ay[i] = params.G * ay;
        out.az[i] = params.G * az;
    }
}

}  // namespace eh
