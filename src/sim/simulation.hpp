#pragma once

#include <cstddef>
#include <filesystem>
#include <limits>
#include <functional>
#include <string>

#include "core/bodies.hpp"
#include "io/scenario.hpp"
#include "physics/diagnostics.hpp"

namespace eh {

/// How and where a run writes its output.
struct RunOptions {
    /// Directory for all output files; created if missing.
    std::filesystem::path output_dir = "output";
    bool write_csv = true;     ///< snapshots.csv
    bool write_binary = true;  ///< snapshots.ehs
    /// Frames that can be queued for the writer thread (see AsyncSnapshotWriter).
    std::size_t queue_slots = 8;
    /// Optional, called on the simulation thread after every completed step of a
    /// fixed-step run (an adaptive run has no known step count).
    std::function<void(std::size_t step, std::size_t total_steps)> on_step;
    /// Optional, called on the simulation thread after every step of any run with
    /// the current time and the end time.
    std::function<void(double time, double end_time)> on_time;
    /// Optional observer of the run (spec 004 R2), called on the simulation thread with
    /// the initial state and then after every completed step. `diagnostics` is the most
    /// recent diagnostics row and `energy_drift` its drift; `bodies` is only valid during
    /// the call. Return false to stop the run: it then writes a diagnostics row and a
    /// snapshot of the state it stopped at, closes its files and returns normally.
    std::function<bool(std::uint64_t step, double time, const Bodies& bodies,
                       const Diagnostics& diagnostics, double energy_drift)>
        on_state;
};

/// Outcome of a completed run.
struct RunResult {
    Bodies final_bodies;
    Diagnostics initial;
    Diagnostics final_state;
    double max_energy_drift = 0.0;  ///< Largest relative drift of E + lost_energy at any diagnostics row.
    std::size_t snapshots_written = 0;
    std::size_t steps_taken = 0;    ///< Integrator steps (adaptive runs: as chosen by the criterion).
    double final_time = 0.0;
    std::size_t merges = 0;         ///< Collisions resolved (each removes one body).
    double lost_energy = 0.0;       ///< Energy removed by merges, see CollisionSystem.
    /// Post-Newtonian runs (spec 003 R11): the smallest black-hole distance in horizon
    /// radii and the largest speed in units of c over all diagnostics rows.
    double min_d_over_rs = std::numeric_limits<double>::infinity();
    double max_v_over_c = 0.0;
    bool stopped = false;  ///< RunOptions::on_state ended the run early.
};

/// A warning for the user when a post-Newtonian run left the range where 1PN is
/// trustworthy (spec 003 R11): `d / r_s` below kMinDistanceOverHorizon or `v / c` above
/// kMaxSpeedOverC. Returns an empty string otherwise (also for runs without c).
std::string post_newtonian_validity_warning(const RunResult& result);

/// Above this many bodies, computing diagnostics every step costs more than the
/// Barnes-Hut force itself (the potential energy is an exact O(N^2) sum).
inline constexpr std::size_t kLargeDiagnosticsBodies = 20000;

/// A warning for the user when the scenario's diagnostics will dominate the run
/// time (spec 002 R18): every-step diagnostics on more than kLargeDiagnosticsBodies
/// bodies. Returns an empty string when there is nothing to warn about.
std::string diagnostics_cost_warning(const Scenario& scenario);

/// Runs a scenario to completion.
///
/// Output files written to `options.output_dir`:
///   diagnostics.csv  a row every `diagnostics_interval` steps (step 0, the last
///                    step and every snapshot included); columns are those of
///                    spec 001 R6 followed by `lost_energy` and `bodies`. The
///                    energy drift is computed on E + lost_energy.
///   snapshots.csv    state every `output_interval` steps (fixed mode) or every
///                    `output_time_interval` (adaptive mode), plus first and last
///   snapshots.ehs    the same frames in the binary format
///
/// With `collisions = true`, overlapping bodies are detected and merged after
/// every step. Adaptive runs also limit the step near close encounters (direct
/// force only); fixed-step runs keep their step, so choose `dt` small enough.
///
/// Snapshots are written by a dedicated thread; the physics loop never waits
/// on the disk unless the writer falls `queue_slots` frames behind.
///
/// Throws ValidationError for an invalid scenario and IoError for any output
/// failure.
RunResult run_simulation(Scenario scenario, const RunOptions& options = {});

}  // namespace eh
