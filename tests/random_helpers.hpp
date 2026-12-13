#pragma once

#include <cstddef>

#include "core/bodies.hpp"

namespace eh::testing {

/// Deterministic pseudo-random generator, so tests do not depend on
/// <random> implementation details across platforms.
struct Lcg {
    unsigned long long state;
    explicit Lcg(unsigned long long seed = 12345) : state(seed) {}
    double next() {  // uniform in [0, 1)
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<double>(state >> 11) / 9007199254740992.0;
    }
};

/// Random cluster of `n` bodies in a cube of side 10 with small velocities.
inline Bodies make_cluster(std::size_t n, unsigned long long seed) {
    Lcg rng(seed);
    Bodies b;
    b.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        b.add(0.5 + rng.next(), {rng.next() * 10, rng.next() * 10, rng.next() * 10},
              {rng.next() - 0.5, rng.next() - 0.5, rng.next() - 0.5});
    }
    return b;
}

}  // namespace eh::testing
