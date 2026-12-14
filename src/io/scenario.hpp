#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "core/bodies.hpp"
#include "physics/gravity.hpp"

namespace eh {

/// Integrator choices selectable from a scenario file.
enum class IntegratorKind { Leapfrog, VelocityVerlet, Yoshida4, Hermite4, PnVerlet };

/// Name used in scenario files: "leapfrog", "velocity_verlet", "yoshida4", "hermite4"
/// or "pn_verlet".
std::string_view to_string(IntegratorKind kind);

/// Force model choices: all pairs, or the Barnes-Hut octree approximation.
enum class ForceKind { Direct, BarnesHut };

/// Name used in scenario files: "direct" or "barnes_hut".
std::string_view to_string(ForceKind kind);

/// Fixed steps (`steps`), or an adaptive shared step up to `end_time` (Hermite4 only).
enum class TimeStepMode { Fixed, Adaptive };
std::string_view to_string(TimeStepMode mode);

/// A complete, validated simulation set-up.
struct Scenario {
    std::string name;
    Bodies bodies;
    IntegratorKind integrator = IntegratorKind::VelocityVerlet;
    ForceKind force = ForceKind::Direct;
    double theta = 0.5;  ///< Barnes-Hut opening angle, in (0, 2]; used only with BarnesHut.
    TimeStepMode time_step = TimeStepMode::Fixed;
    double dt = 0.0;  ///< The step (fixed mode) or the largest allowed step (adaptive mode).
    double eta = 0.02;  ///< Aarseth accuracy parameter; adaptive mode only.

    // Fixed mode: run `steps` steps, writing a snapshot every `output_interval` steps.
    std::size_t steps = 0;
    std::size_t output_interval = 1;

    // Adaptive mode: run to `end_time`, writing a snapshot every `output_time_interval`.
    double end_time = 0.0;
    double output_time_interval = 0.0;

    std::size_t diagnostics_interval = 1;  ///< Compute diagnostics every this many steps.
    bool collisions = false;  ///< Merge bodies whose radii overlap.
    GravityParams gravity;    ///< G, softening and thread count.
    /// Speed of light for post-Newtonian gravity (spec 003); empty means Newtonian.
    std::optional<double> speed_of_light;
};

/// Parses a scenario from TOML text. `source` is only used in error messages.
///
/// Format (keys marked "fixed" or "adaptive" apply to that time-step mode only):
///
///   name = "two-body"                 # optional
///
///   [simulation]
///   integrator = "velocity_verlet"    # "leapfrog", "velocity_verlet", "yoshida4", "hermite4" or "pn_verlet"; required
///   force = "direct"                  # optional: "direct" (default) or "barnes_hut"
///   theta = 0.5                       # optional, in (0, 2]; barnes_hut only
///   time_step = "fixed"               # optional: "fixed" (default) or "adaptive"
///   dt = 0.01                         # required, > 0 (adaptive: the largest step)
///   steps = 1000                      # fixed: required, > 0
///   output_interval = 10              # fixed: optional, default 1, > 0
///   eta = 0.02                        # adaptive: optional, > 0
///   end_time = 100.0                  # adaptive: required, > 0
///   output_time_interval = 1.0        # adaptive: optional, > 0, default end_time
///   diagnostics_interval = 1          # optional, default 1, > 0 (steps)
///   collisions = false                # optional: merge overlapping bodies
///   speed_of_light = 100.0            # optional, > 0: 1PN gravity; needs integrator = "pn_verlet"
///                                     # and force = "direct" (and pn_verlet needs this key)
///   softening = 0.0                   # optional, default 0, >= 0
///   G = 1.0                           # optional, default 1, > 0
///   threads = 0                       # optional, default 0 (= OpenMP default)
///
///   [[body]]                          # at least one
///   mass = 1.0                        # >= 0
///   position = [0.0, 0.0, 0.0]
///   velocity = [0.0, 0.0, 0.0]        # optional, default at rest
///   radius = 0.0                      # optional, >= 0; 0 = point mass, never collides
///   black_hole = false                # optional; true needs speed_of_light and a positive
///                                     # mass, and sets radius = 2 G mass / c^2 (do not give radius)
///
/// Unknown keys are rejected so typos do not pass silently, and so are
/// incompatible combinations: `hermite4` with `barnes_hut` (Barnes-Hut provides
/// no jerks), `time_step = "adaptive"` without `hermite4`, `steps` together with
/// adaptive mode, and keys that belong to the other time-step mode.
/// Throws ValidationError, with the source and the offending key, for any
/// syntax or semantic problem.
Scenario parse_scenario(std::string_view toml_text, const std::string& source = "<string>");

/// Reads and parses a scenario file. Throws IoError if it cannot be read.
Scenario load_scenario(const std::filesystem::path& path);

}  // namespace eh
