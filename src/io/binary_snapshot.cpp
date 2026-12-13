#include "io/binary_snapshot.hpp"

#include <array>
#include <bit>
#include <cstring>

#include "core/error.hpp"

namespace eh {

static_assert(std::endian::native == std::endian::little,
              "the binary snapshot format is little-endian; add byte swapping for big-endian hosts");
static_assert(sizeof(double) == 8, "the binary snapshot format needs 64-bit doubles");

namespace {

constexpr std::array<char, 8> kMagic = {'E', 'H', 'S', 'N', 'A', 'P', '\0', '\0'};

template <class T>
void put(std::ostream& out, const T& value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
}

template <class T>
bool get(std::istream& in, T& value) {
    in.read(reinterpret_cast<char*>(&value), sizeof(T));
    return in.gcount() == static_cast<std::streamsize>(sizeof(T));
}

void put_array(std::ostream& out, const std::vector<double>& v) {
    out.write(reinterpret_cast<const char*>(v.data()),
              static_cast<std::streamsize>(v.size() * sizeof(double)));
}

}  // namespace

BinarySnapshotWriter::BinarySnapshotWriter(const std::filesystem::path& path,
                                           std::uint32_t body_count)
    : out_(path, std::ios::out | std::ios::binary | std::ios::trunc),
      path_(path),
      body_count_(body_count) {
    if (!out_) throw IoError("cannot open for writing: " + path.string());
    if (body_count == 0) throw ValidationError("binary snapshot needs at least one body");
    out_.write(kMagic.data(), kMagic.size());
    put(out_, kBinarySnapshotVersion);
    put(out_, body_count_);
    put(out_, std::uint32_t{0});
    if (!out_) throw IoError("write failed: " + path.string());
}

void BinarySnapshotWriter::write(const SnapshotFrame& frame) {
    const Bodies& b = frame.bodies;
    if (b.size() != body_count_) {
        throw ValidationError("frame has " + std::to_string(b.size()) + " bodies, expected " +
                              std::to_string(body_count_));
    }
    put(out_, frame.step);
    put(out_, frame.time);
    put_array(out_, b.masses());
    put_array(out_, b.px());
    put_array(out_, b.py());
    put_array(out_, b.pz());
    put_array(out_, b.vx());
    put_array(out_, b.vy());
    put_array(out_, b.vz());
    if (!out_) throw IoError("write failed: " + path_.string());
}

void BinarySnapshotWriter::flush() {
    out_.flush();
    if (!out_) throw IoError("flush failed: " + path_.string());
}

BinarySnapshotReader::BinarySnapshotReader(const std::filesystem::path& path)
    : in_(path, std::ios::in | std::ios::binary), path_(path) {
    if (!in_) throw IoError("cannot open for reading: " + path.string());

    std::array<char, 8> magic{};
    in_.read(magic.data(), magic.size());
    if (in_.gcount() != static_cast<std::streamsize>(magic.size()) || magic != kMagic) {
        throw IoError("not an Event Horizon snapshot file: " + path.string());
    }

    std::uint32_t version = 0;
    std::uint32_t reserved = 0;
    if (!get(in_, version) || !get(in_, body_count_) || !get(in_, reserved)) {
        throw IoError("truncated snapshot header: " + path.string());
    }
    if (version != kBinarySnapshotVersion) {
        throw IoError("unsupported snapshot version " + std::to_string(version) + ": " +
                      path.string());
    }
    if (body_count_ == 0) throw IoError("snapshot header declares zero bodies: " + path.string());
    buffer_.resize(static_cast<std::size_t>(body_count_) * 7);
}

bool BinarySnapshotReader::read_next(SnapshotFrame& frame) {
    std::uint64_t step = 0;
    in_.read(reinterpret_cast<char*>(&step), sizeof(step));
    if (in_.gcount() == 0) return false;  // clean end of file
    if (in_.gcount() != static_cast<std::streamsize>(sizeof(step))) {
        throw IoError("truncated frame: " + path_.string());
    }

    double time = 0.0;
    if (!get(in_, time)) throw IoError("truncated frame: " + path_.string());

    in_.read(reinterpret_cast<char*>(buffer_.data()),
             static_cast<std::streamsize>(buffer_.size() * sizeof(double)));
    if (in_.gcount() != static_cast<std::streamsize>(buffer_.size() * sizeof(double))) {
        throw IoError("truncated frame: " + path_.string());
    }

    const std::size_t n = body_count_;
    const double* m = buffer_.data();
    Bodies bodies;
    bodies.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        bodies.add(m[i], {m[n + i], m[2 * n + i], m[3 * n + i]},
                   {m[4 * n + i], m[5 * n + i], m[6 * n + i]});
    }
    frame.step = step;
    frame.time = time;
    frame.bodies = std::move(bodies);
    return true;
}

}  // namespace eh
