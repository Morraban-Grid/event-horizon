#pragma once

#include <concepts>
#include <cstddef>
#include <filesystem>
#include <memory>

#include "io/binary_snapshot.hpp"
#include "io/snapshot.hpp"

namespace eh::view {

/// Where the viewer gets its frames from (spec 004 R3). The scene, the camera and the
/// renderers know nothing about files or threads, only about this concept.
///
///   next(frame)    reads the next frame; false at the end (a live source: no new frame yet)
///   seekable()     whether seek() works (replay yes, live no)
///   frame_count()  frames in the source, 0 when unknown (live)
///   position()     index of the frame next() will deliver
///   seek(index)    moves to a frame; throws ValidationError if not seekable or out of range
template <class S>
concept FrameSource = requires(S s, SnapshotFrame& frame, std::size_t index) {
    { s.next(frame) } -> std::convertible_to<bool>;
    { s.seekable() } -> std::convertible_to<bool>;
    { s.frame_count() } -> std::convertible_to<std::size_t>;
    { s.position() } -> std::convertible_to<std::size_t>;
    s.seek(index);
};

/// Plays back a binary snapshot file of version 1, 2 or 3 (spec 004 R1).
///
/// The file is scanned once at construction to count its frames. Frames can have
/// different body counts (merges); bodies are identified by their stable id. Seeking
/// backwards reopens the file and reads forward, so it costs O(frames).
class ReplaySource {
public:
    /// Throws IoError for a missing or malformed file and ValidationError for a file
    /// without frames.
    explicit ReplaySource(const std::filesystem::path& path);

    bool next(SnapshotFrame& frame);
    bool seekable() const { return true; }
    std::size_t frame_count() const { return count_; }
    std::size_t position() const { return position_; }
    void seek(std::size_t index);

    std::uint32_t version() const { return version_; }

private:
    void reopen();

    std::filesystem::path path_;
    std::unique_ptr<BinarySnapshotReader> reader_;
    std::size_t count_ = 0;
    std::size_t position_ = 0;
    std::uint32_t version_ = 0;
    SnapshotFrame scratch_;
};

static_assert(FrameSource<ReplaySource>);

}  // namespace eh::view
