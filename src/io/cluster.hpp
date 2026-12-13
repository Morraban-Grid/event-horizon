#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include "io/scenario.hpp"

namespace eh {

/// Parameters of a generated star cluster.
struct ClusterOptions {
    std::size_t bodies = 100;  ///< At least 2.
    std::uint64_t seed = 1;
    double dt = 1e-3;
    std::size_t steps = 1000;
    double softening = 0.05;
};

/// Generates a roughly virialized cluster in natural units (G = 1): equal
/// masses summing to 1, positions uniform in a sphere of radius 1, random
/// velocities with a virial ratio of about 1/2, centre of mass at rest at the
/// origin.
///
/// The generator uses only basic arithmetic (no libm, no <random>
/// distributions), so the same options give the same cluster on every
/// platform. Throws ValidationError for invalid options.
Scenario make_random_cluster(const ClusterOptions& options);

/// Serializes a scenario to TOML that parse_scenario reads back exactly
/// (numbers are written with 17 significant digits).
std::string to_toml(const Scenario& scenario);

}  // namespace eh
