#pragma once

#include <filesystem>
#include <fstream>

#include "io/snapshot.hpp"

namespace eh {

/// Writes snapshots as CSV in long format, one row per body per frame:
///
///   step,time,id,mass,x,y,z,vx,vy,vz,kind
///
/// `kind` is 0 for an ordinary body and 1 for a black hole.
///
/// `id` is the stable body id (it does not change when other bodies merge away).
/// Numbers use 17 significant digits so doubles round-trip exactly.
class CsvSnapshotWriter : public SnapshotSink {
public:
    /// Creates (or truncates) the file and writes the header.
    /// Throws IoError if the file cannot be opened.
    explicit CsvSnapshotWriter(const std::filesystem::path& path);

    void write(const SnapshotFrame& frame) override;
    void flush() override;

private:
    std::ofstream out_;
    std::filesystem::path path_;
};

}  // namespace eh
