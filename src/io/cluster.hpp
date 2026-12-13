#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "io/scenario.hpp"

namespace eh {

/// Spatial and velocity distribution of a generated cluster.
enum class ClusterModel {
    Uniform,  ///< Uniform sphere of radius 1, virialized random velocities.
    Cold,     ///< Uniform sphere of radius 1 at rest: collapses in about 1.1 time units.
    Plummer,  ///< Plummer sphere (scale radius 1) in equilibrium.
};

std::string_view to_string(ClusterModel model);

/// Parameters of a generated star cluster.
struct ClusterOptions {
    std::size_t bodies = 100;  ///< At least 2.
    std::uint64_t seed = 1;
    ClusterModel model = ClusterModel::Uniform;
    double dt = 1e-3;
    std::size_t steps = 1000;
    double softening = 0.05;
    double radius = 0.0;  ///< Collision radius of every body (0 = point masses).
    IntegratorKind integrator = IntegratorKind::VelocityVerlet;
    ForceKind force = ForceKind::Direct;
    double theta = 0.5;                    ///< Barnes-Hut only.
    std::size_t diagnostics_interval = 1;  ///< Steps between diagnostics rows.
    bool collisions = false;
};

/// Generates a cluster in natural units (G = 1): equal masses summing to 1 and
/// the centre of mass at rest at the origin. See ClusterModel for the shapes; the
/// uniform sphere has a virial ratio of about 1/2.
///
/// The Uniform and Cold models use only basic arithmetic (no libm, no <random>
/// distributions), so the same options give the same cluster on every platform.
/// The Plummer model also needs a cube root and may differ in the last bits
/// between math libraries, which is why shipped scenarios are committed as files.
/// Throws ValidationError for invalid options.
Scenario make_random_cluster(const ClusterOptions& options);

/// Serializes a scenario to TOML that parse_scenario reads back exactly
/// (numbers are written with 17 significant digits).
std::string to_toml(const Scenario& scenario);

}  // namespace eh
