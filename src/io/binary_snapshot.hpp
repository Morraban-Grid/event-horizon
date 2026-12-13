#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <vector>

#include "io/snapshot.hpp"

namespace eh {

/// Compact binary snapshot format. All values are little-endian.
///
/// Header (20 bytes, both versions):
///   char[8]  magic    "EHSNAP\0\0"
///   uint32   version  1 or 2
///   uint32   bodies   version 1: N, the body count of every frame; version 2: 0
///   uint32   reserved 0
///
/// Version 2 (written by this code), then any number of frames, each:
///   uint64   step
///   float64  time
///   uint32   n        bodies in this frame (at least 1; it may change between
///                     frames because merged bodies disappear)
///   uint32   reserved 0
///   uint32   id[n]    stable body ids
///   float64  mass[n], radius[n], x[n], y[n], z[n], vx[n], vy[n], vz[n]
///
/// Version 1 (written by v0.1, still readable): frames of the fixed size N, with
/// no ids and no radii:
///   uint64   step
///   float64  time
///   float64  mass[N], x[N], y[N], z[N], vx[N], vy[N], vz[N]
/// Reading a v1 frame gives ids 0..N-1 and radius 0.
inline constexpr std::uint32_t kBinarySnapshotVersion = 2;

/// Writes frames in the version 2 format.
class BinarySnapshotWriter : public SnapshotSink {
public:
    /// Creates (or truncates) the file and writes the header.
    /// Throws IoError if the file cannot be opened.
    explicit BinarySnapshotWriter(const std::filesystem::path& path);

    /// Throws ValidationError for a frame without bodies and IoError on a failed write.
    void write(const SnapshotFrame& frame) override;
    void flush() override;

private:
    std::ofstream out_;
    std::filesystem::path path_;
};

/// Reads frames from version 1 and version 2 files.
class BinarySnapshotReader {
public:
    /// Opens the file and validates the header.
    /// Throws IoError on a missing file, bad magic, unsupported version or a
    /// version 1 header with an empty body count.
    explicit BinarySnapshotReader(const std::filesystem::path& path);

    /// 1 or 2.
    std::uint32_t version() const { return version_; }

    /// Version 1: the body count of every frame. Version 2: 0 (it varies per frame).
    std::uint32_t body_count() const { return body_count_; }

    /// Reads the next frame into `frame`. Returns false at a clean end of
    /// file. Throws IoError if the file ends in the middle of a frame or a frame
    /// is inconsistent (zero or impossible body count, repeated ids, invalid values).
    bool read_next(SnapshotFrame& frame);

private:
    bool read_v1(SnapshotFrame& frame);
    bool read_v2(SnapshotFrame& frame);

    std::ifstream in_;
    std::filesystem::path path_;
    std::uint32_t version_ = 0;
    std::uint32_t body_count_ = 0;
    std::uint64_t file_size_ = 0;
    std::vector<double> buffer_;
    std::vector<std::uint32_t> ids_;
};

}  // namespace eh
