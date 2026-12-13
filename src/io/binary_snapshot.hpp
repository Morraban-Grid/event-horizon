#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#include "io/snapshot.hpp"

namespace eh {

/// Compact binary snapshot format, version 1. All values are little-endian.
///
/// Header (20 bytes):
///   char[8]  magic    "EHSNAP\0\0"
///   uint32   version  1
///   uint32   bodies   number of bodies N in every frame
///   uint32   reserved 0
///
/// Then any number of frames, each:
///   uint64   step
///   float64  time
///   float64  mass[N], x[N], y[N], z[N], vx[N], vy[N], vz[N]
inline constexpr std::uint32_t kBinarySnapshotVersion = 1;

/// Writes frames in the binary format above.
class BinarySnapshotWriter : public SnapshotSink {
public:
    /// Creates (or truncates) the file and writes the header.
    /// Throws IoError if the file cannot be opened.
    BinarySnapshotWriter(const std::filesystem::path& path, std::uint32_t body_count);

    /// Throws ValidationError if the frame has a different number of bodies.
    void write(const SnapshotFrame& frame) override;
    void flush() override;

private:
    std::ofstream out_;
    std::filesystem::path path_;
    std::uint32_t body_count_;
};

/// Reads frames written by BinarySnapshotWriter.
class BinarySnapshotReader {
public:
    /// Opens the file and validates the header.
    /// Throws IoError on a missing file, bad magic, unsupported version or
    /// an empty body count.
    explicit BinarySnapshotReader(const std::filesystem::path& path);

    std::uint32_t body_count() const { return body_count_; }

    /// Reads the next frame into `frame`. Returns false at a clean end of
    /// file. Throws IoError if the file ends in the middle of a frame.
    bool read_next(SnapshotFrame& frame);

private:
    std::ifstream in_;
    std::filesystem::path path_;
    std::uint32_t body_count_ = 0;
    std::vector<double> buffer_;
};

}  // namespace eh
