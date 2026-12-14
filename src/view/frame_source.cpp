#include "view/frame_source.hpp"

#include "core/error.hpp"

namespace eh::view {

ReplaySource::ReplaySource(const std::filesystem::path& path) : path_(path) {
    reader_ = std::make_unique<BinarySnapshotReader>(path_);
    version_ = reader_->version();
    while (reader_->read_next(scratch_)) ++count_;
    if (count_ == 0) throw ValidationError("snapshot file has no frames: " + path_.string());
    reopen();
}

void ReplaySource::reopen() {
    reader_ = std::make_unique<BinarySnapshotReader>(path_);
    position_ = 0;
}

bool ReplaySource::next(SnapshotFrame& frame) {
    if (position_ >= count_) return false;
    if (!reader_->read_next(frame)) return false;
    ++position_;
    return true;
}

void ReplaySource::seek(std::size_t index) {
    if (index >= count_) {
        throw ValidationError("frame " + std::to_string(index) + " is out of range (the file has " +
                              std::to_string(count_) + " frames)");
    }
    if (index < position_) reopen();
    while (position_ < index) {
        if (!reader_->read_next(scratch_)) throw IoError("snapshot file ended early: " + path_.string());
        ++position_;
    }
}

}  // namespace eh::view
