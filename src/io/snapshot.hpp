#pragma once

#include <cstdint>

#include "core/bodies.hpp"

namespace eh {

/// The full state of the simulation at one instant.
struct SnapshotFrame {
    std::uint64_t step = 0;
    double time = 0.0;
    Bodies bodies;
};

/// Destination for snapshot frames (a file format, a test recorder, ...).
class SnapshotSink {
public:
    virtual ~SnapshotSink() = default;
    /// Writes one frame. Throws IoError on failure.
    virtual void write(const SnapshotFrame& frame) = 0;
    /// Flushes buffered output. Throws IoError on failure.
    virtual void flush() = 0;
};

}  // namespace eh
