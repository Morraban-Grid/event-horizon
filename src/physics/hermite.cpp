#include "physics/hermite.hpp"

#include <cmath>

namespace eh {

namespace detail {

void check_hermite_step(const Bodies& bodies, const Accelerations& acc, const Jerks& jerk,
                        double dt) {
    if (!std::isfinite(dt) || dt <= 0.0) {
        throw ValidationError("time step dt must be finite and positive");
    }
    if (acc.size() != bodies.size() || jerk.size() != bodies.size()) {
        throw ValidationError(
            "accelerations and jerks are not primed: call force.compute(bodies, acc, jerk) first");
    }
}

}  // namespace detail

AdaptiveHermite4::AdaptiveHermite4(double eta, double max_dt) : eta_(eta), max_dt_(max_dt) {
    if (!std::isfinite(eta) || eta <= 0.0) {
        throw ValidationError("eta must be finite and positive");
    }
    if (!std::isfinite(max_dt) || max_dt <= 0.0) {
        throw ValidationError("maximum time step must be finite and positive");
    }
}

}  // namespace eh
