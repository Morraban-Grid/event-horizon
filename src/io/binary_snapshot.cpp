#include "io/binary_snapshot.hpp"

#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <system_error>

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

BinarySnapshotWriter::BinarySnapshotWriter(const std::filesystem::path& path)
    : out_(path, std::ios::out | std::ios::binary | std::ios::trunc), path_(path) {
    if (!out_) throw IoError("cannot open for writing: " + path.string());
    out_.write(kMagic.data(), kMagic.size());
    put(out_, kBinarySnapshotVersion);
    put(out_, std::uint32_t{0});  // body count: varies per frame in version 2
    put(out_, std::uint32_t{0});
    if (!out_) throw IoError("write failed: " + path.string());
}

void BinarySnapshotWriter::write(const SnapshotFrame& frame) {
    const Bodies& b = frame.bodies;
    if (b.size() == 0) throw ValidationError("a snapshot frame needs at least one body");
    if (b.size() > std::numeric_limits<std::uint32_t>::max()) {
        throw ValidationError("too many bodies for the snapshot format");
    }
    put(out_, frame.step);
    put(out_, frame.time);
    put(out_, static_cast<std::uint32_t>(b.size()));
    put(out_, std::uint32_t{0});
    out_.write(reinterpret_cast<const char*>(b.ids().data()),
               static_cast<std::streamsize>(b.size() * sizeof(std::uint32_t)));
    out_.write(reinterpret_cast<const char*>(b.kinds().data()),
               static_cast<std::streamsize>(b.size()));
    put_array(out_, b.masses());
    put_array(out_, b.radii());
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

    std::uint32_t reserved = 0;
    if (!get(in_, version_) || !get(in_, body_count_) || !get(in_, reserved)) {
        throw IoError("truncated snapshot header: " + path.string());
    }
    if (version_ < 1 || version_ > 3) {
        throw IoError("unsupported snapshot version " + std::to_string(version_) + ": " +
                      path.string());
    }
    if (version_ == 1 && body_count_ == 0) {
        throw IoError("snapshot header declares zero bodies: " + path.string());
    }

    std::error_code ec;
    file_size_ = std::filesystem::file_size(path, ec);
    if (ec) throw IoError("cannot read the size of: " + path.string());
    if (version_ == 1) buffer_.resize(static_cast<std::size_t>(body_count_) * 7);
}

bool BinarySnapshotReader::read_next(SnapshotFrame& frame) {
    return version_ == 1 ? read_v1(frame) : read_v2_or_v3(frame);
}

bool BinarySnapshotReader::read_v1(SnapshotFrame& frame) {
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
    try {
        for (std::size_t i = 0; i < n; ++i) {
            bodies.add(m[i], {m[n + i], m[2 * n + i], m[3 * n + i]},
                       {m[4 * n + i], m[5 * n + i], m[6 * n + i]});
        }
    } catch (const ValidationError& e) {
        throw IoError(std::string("invalid frame: ") + e.what() + ": " + path_.string());
    }
    frame.step = step;
    frame.time = time;
    frame.bodies = std::move(bodies);
    return true;
}

bool BinarySnapshotReader::read_v2_or_v3(SnapshotFrame& frame) {
    const bool has_kind = version_ >= 3;
    std::uint64_t step = 0;
    in_.read(reinterpret_cast<char*>(&step), sizeof(step));
    if (in_.gcount() == 0) return false;  // clean end of file
    if (in_.gcount() != static_cast<std::streamsize>(sizeof(step))) {
        throw IoError("truncated frame: " + path_.string());
    }

    double time = 0.0;
    std::uint32_t n = 0;
    std::uint32_t reserved = 0;
    if (!get(in_, time) || !get(in_, n) || !get(in_, reserved)) {
        throw IoError("truncated frame: " + path_.string());
    }
    if (n == 0) throw IoError("frame declares zero bodies: " + path_.string());

    // Never trust n before checking it against what the file can still hold, so a
    // corrupt count cannot trigger a huge allocation.
    const auto here = static_cast<std::uint64_t>(in_.tellg());
    const std::uint64_t per_body = sizeof(std::uint32_t) + (has_kind ? 1 : 0) + 8 * sizeof(double);
    const std::uint64_t needed = static_cast<std::uint64_t>(n) * per_body;
    if (here > file_size_ || needed > file_size_ - here) {
        throw IoError("truncated frame: " + path_.string());
    }

    ids_.resize(n);
    buffer_.resize(static_cast<std::size_t>(n) * 8);
    in_.read(reinterpret_cast<char*>(ids_.data()),
             static_cast<std::streamsize>(ids_.size() * sizeof(std::uint32_t)));
    if (has_kind) {
        kinds_.resize(n);
        in_.read(reinterpret_cast<char*>(kinds_.data()), static_cast<std::streamsize>(n));
    }
    in_.read(reinterpret_cast<char*>(buffer_.data()),
             static_cast<std::streamsize>(buffer_.size() * sizeof(double)));
    if (!in_) throw IoError("truncated frame: " + path_.string());

    const double* m = buffer_.data();  // mass, radius, x, y, z, vx, vy, vz
    Bodies bodies;
    bodies.reserve(n);
    try {
        for (std::size_t i = 0; i < n; ++i) {
            bodies.add_with_id(ids_[i], m[i], {m[2 * n + i], m[3 * n + i], m[4 * n + i]},
                               {m[5 * n + i], m[6 * n + i], m[7 * n + i]}, m[n + i],
                               has_kind ? static_cast<BodyKind>(kinds_[i]) : BodyKind::Ordinary);
        }
    } catch (const ValidationError& e) {
        throw IoError(std::string("invalid frame: ") + e.what() + ": " + path_.string());
    }
    frame.step = step;
    frame.time = time;
    frame.bodies = std::move(bodies);
    return true;
}

}  // namespace eh
