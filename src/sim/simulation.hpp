#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>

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
    /// Optional, called on the simulation thread after every completed step.
    std::function<void(std::size_t step, std::size_t total_steps)> on_step;
};

/// Outcome of a completed run.
struct RunResult {
    Bodies final_bodies;
    Diagnostics initial;
    Diagnostics final_state;
    double max_energy_drift = 0.0;  ///< Largest relative drift seen at any step.
    std::size_t snapshots_written = 0;
};

/// Runs a scenario to completion.
///
/// Output files written to `options.output_dir`:
///   diagnostics.csv  one row per step (step 0 included), see spec 001 R6
///   snapshots.csv    state every `output_interval` steps, plus first and last
///   snapshots.ehs    the same frames in the binary format
///
/// Snapshots are written by a dedicated thread; the physics loop never waits
/// on the disk unless the writer falls `queue_slots` frames behind.
///
/// Throws ValidationError for an invalid scenario and IoError for any output
/// failure.
RunResult run_simulation(Scenario scenario, const RunOptions& options = {});

}  // namespace eh
