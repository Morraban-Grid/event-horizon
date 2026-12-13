#include "physics/diagnostics.hpp"

#include <cmath>

namespace eh {

Diagnostics compute_diagnostics(const Bodies& bodies, const GravityParams& params) {
    Diagnostics d;
    const std::size_t n = bodies.size();
    const double eps2 = params.softening * params.softening;

    for (std::size_t i = 0; i < n; ++i) {
        const double m = bodies.mass(i);
        const Vec3 r = bodies.position(i);
        const Vec3 v = bodies.velocity(i);

        d.kinetic_energy += 0.5 * m * norm2(v);
        d.momentum += m * v;
        d.angular_momentum += m * cross(r, v);

        for (std::size_t j = i + 1; j < n; ++j) {
            const double r2 = norm2(bodies.position(j) - r) + eps2;
            if (r2 == 0.0) continue;
            d.potential_energy -= params.G * m * bodies.mass(j) / std::sqrt(r2);
        }
    }

    d.total_energy = d.kinetic_energy + d.potential_energy;
    return d;
}

double relative_energy_drift(double initial_energy, double current_energy) {
    const double diff = std::abs(current_energy - initial_energy);
    return initial_energy == 0.0 ? diff : diff / std::abs(initial_energy);
}

}  // namespace eh
