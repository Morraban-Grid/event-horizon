#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace eh::view {

/// The columns of `diagnostics.csv` that the HUD shows (spec 004 R11).
struct DiagnosticsRow {
    std::uint64_t step = 0;
    double energy_drift = 0.0;
    std::uint64_t bodies = 0;
    std::optional<double> d_over_rs;  ///< post-Newtonian runs only
    std::optional<double> v_over_c;   ///< post-Newtonian runs only
};

/// The diagnostics of a recorded run. A snapshot file does not carry the energy drift or
/// the validity indicators, so the viewer reads them from the CSV written next to it.
class DiagnosticsLog {
public:
    DiagnosticsLog() = default;

    /// Reads a diagnostics CSV; columns are found by name. Throws IoError if the file
    /// cannot be read, lacks a required column or has a malformed row.
    static DiagnosticsLog load(const std::filesystem::path& path);

    bool empty() const { return rows_.empty(); }
    /// The newest row at or before `step`, or nullptr if there is none.
    const DiagnosticsRow* at(std::uint64_t step) const;
    /// Bodies removed by merges up to `step` (0 without rows).
    std::uint64_t merges_at(std::uint64_t step) const;

private:
    std::vector<DiagnosticsRow> rows_;  // ascending by step
};

}  // namespace eh::view
