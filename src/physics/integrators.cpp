#include "physics/integrators.hpp"

#include <cmath>

#include "core/error.hpp"

namespace eh::detail {

void check_step(const Bodies& bodies, const Accelerations& acc, double dt) {
    if (!std::isfinite(dt) || dt <= 0.0) {
        throw ValidationError("time step dt must be finite and positive");
    }
    if (acc.size() != bodies.size()) {
        throw ValidationError("accelerations are not primed: call force.compute first");
    }
}

}  // namespace eh::detail
