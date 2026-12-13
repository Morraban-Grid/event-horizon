#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>

#include "core/bodies.hpp"
#include "physics/gravity.hpp"

namespace eh {

/// Integrator choices selectable from a scenario file.
enum class IntegratorKind { Leapfrog, VelocityVerlet };

/// Name used in scenario files: "leapfrog" or "velocity_verlet".
std::string_view to_string(IntegratorKind kind);

/// A complete, validated simulation set-up.
struct Scenario {
    std::string name;
    Bodies bodies;
    IntegratorKind integrator = IntegratorKind::VelocityVerlet;
    double dt = 0.0;
    std::size_t steps = 0;
    std::size_t output_interval = 1;  ///< Write a snapshot every this many steps.
    GravityParams gravity;            ///< G, softening and thread count.
};

/// Parses a scenario from TOML text. `source` is only used in error messages.
///
/// Format:
///
///   name = "two-body"                 # optional
///
///   [simulation]
///   integrator = "velocity_verlet"    # or "leapfrog"; required
///   dt = 0.01                         # required, > 0
///   steps = 1000                      # required, > 0
///   output_interval = 10              # optional, default 1, > 0
///   softening = 0.0                   # optional, default 0, >= 0
///   G = 1.0                           # optional, default 1, > 0
///   threads = 0                       # optional, default 0 (= OpenMP default)
///
///   [[body]]                          # at least one
///   mass = 1.0                        # >= 0
///   position = [0.0, 0.0, 0.0]
///   velocity = [0.0, 0.0, 0.0]        # optional, default at rest
///
/// Unknown keys are rejected so typos do not pass silently.
/// Throws ValidationError, with the source and the offending key, for any
/// syntax or semantic problem.
Scenario parse_scenario(std::string_view toml_text, const std::string& source = "<string>");

/// Reads and parses a scenario file. Throws IoError if it cannot be read.
Scenario load_scenario(const std::filesystem::path& path);

}  // namespace eh
