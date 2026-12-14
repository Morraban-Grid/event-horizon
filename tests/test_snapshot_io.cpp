#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "io/csv_writer.hpp"
#include "random_helpers.hpp"
#include "temp_dir.hpp"

using eh::Bodies;
using eh::SnapshotFrame;

namespace {

SnapshotFrame make_frame(std::uint64_t step, std::size_t n, unsigned long long seed) {
    SnapshotFrame f;
    f.step = step;
    f.time = 0.1 * static_cast<double>(step) + 1.0 / 3.0;  // not exactly representable in decimal
    f.bodies = eh::testing::make_cluster(n, seed);
    return f;
}

bool same_bits(double a, double b) { return std::memcmp(&a, &b, sizeof(double)) == 0; }

void require_same(const SnapshotFrame& a, const SnapshotFrame& b) {
    REQUIRE(a.step == b.step);
    REQUIRE(same_bits(a.time, b.time));
    REQUIRE(a.bodies.size() == b.bodies.size());
    for (std::size_t i = 0; i < a.bodies.size(); ++i) {
        CHECK(a.bodies.id(i) == b.bodies.id(i));
        CHECK(a.bodies.kind(i) == b.bodies.kind(i));
        CHECK(same_bits(a.bodies.radius(i), b.bodies.radius(i)));
        CHECK(same_bits(a.bodies.mass(i), b.bodies.mass(i)));
        CHECK(same_bits(a.bodies.px()[i], b.bodies.px()[i]));
        CHECK(same_bits(a.bodies.py()[i], b.bodies.py()[i]));
        CHECK(same_bits(a.bodies.pz()[i], b.bodies.pz()[i]));
        CHECK(same_bits(a.bodies.vx()[i], b.bodies.vx()[i]));
        CHECK(same_bits(a.bodies.vy()[i], b.bodies.vy()[i]));
        CHECK(same_bits(a.bodies.vz()[i], b.bodies.vz()[i]));
    }
}

std::vector<std::string> read_lines(const std::filesystem::path& path) {
    std::ifstream in(path);
    std::vector<std::string> lines;
    for (std::string line; std::getline(in, line);) lines.push_back(line);
    return lines;
}

}  // namespace

TEST_CASE("CSV writer produces a header and one row per body per frame", "[csv]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("out.csv");
    {
        eh::CsvSnapshotWriter w(path);
        w.write(make_frame(0, 3, 1));
        w.write(make_frame(10, 3, 2));
        w.flush();
    }
    const auto lines = read_lines(path);
    REQUIRE(lines.size() == 1 + 3 + 3);
    CHECK(lines[0] == "step,time,id,mass,x,y,z,vx,vy,vz,kind");
    CHECK(lines[1].rfind("0,", 0) == 0);
    CHECK(lines[4].rfind("10,", 0) == 0);
}

TEST_CASE("CSV values round-trip exactly", "[csv]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("out.csv");
    const SnapshotFrame frame = make_frame(7, 5, 3);
    {
        eh::CsvSnapshotWriter w(path);
        w.write(frame);
    }
    const auto lines = read_lines(path);
    REQUIRE(lines.size() == 6);
    for (std::size_t i = 0; i < 5; ++i) {
        std::stringstream row(lines[1 + i]);
        std::string field;
        std::vector<double> v;
        std::getline(row, field, ',');  // step
        std::getline(row, field, ',');  // time
        CHECK(same_bits(std::stod(field), frame.time));
        std::getline(row, field, ',');  // id
        CHECK(std::stoul(field) == i);
        while (std::getline(row, field, ',')) v.push_back(std::stod(field));
        REQUIRE(v.size() == 8);  // mass, x, y, z, vx, vy, vz, kind
        CHECK(v[7] == 0.0);
        CHECK(same_bits(v[0], frame.bodies.mass(i)));
        CHECK(same_bits(v[1], frame.bodies.px()[i]));
        CHECK(same_bits(v[6], frame.bodies.vz()[i]));
    }
}

TEST_CASE("CSV writer reports an unwritable path", "[csv][validation]") {
    eh::testing::TempDir dir;
    CHECK_THROWS_AS(eh::CsvSnapshotWriter(dir.file("no_such_dir/out.csv")), eh::IoError);
}

TEST_CASE("A7: binary snapshots round-trip bit for bit", "[binary][A7]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("out.ehs");
    const SnapshotFrame f0 = make_frame(0, 64, 11);
    const SnapshotFrame f1 = make_frame(25, 64, 12);
    const SnapshotFrame f2 = make_frame(50, 64, 13);
    {
        eh::BinarySnapshotWriter w(path);
        w.write(f0);
        w.write(f1);
        w.write(f2);
        w.flush();
    }

    eh::BinarySnapshotReader r(path);
    CHECK(r.version() == 3);
    SnapshotFrame got;
    REQUIRE(r.read_next(got));
    require_same(got, f0);
    REQUIRE(r.read_next(got));
    require_same(got, f1);
    REQUIRE(r.read_next(got));
    require_same(got, f2);
    CHECK_FALSE(r.read_next(got));  // clean end of file
}

TEST_CASE("Binary file with no frames reads as empty", "[binary]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("empty.ehs");
    { eh::BinarySnapshotWriter w(path); }
    eh::BinarySnapshotReader r(path);
    SnapshotFrame f;
    CHECK_FALSE(r.read_next(f));
}

TEST_CASE("Binary format has the documented size", "[binary]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("size.ehs");
    {
        eh::BinarySnapshotWriter w(path);
        w.write(make_frame(0, 10, 1));
        w.write(make_frame(1, 10, 1));
    }
    const std::size_t header = 20;
    const std::size_t frame = 8 + 8 + 4 + 4 + 10 * 4 + 10 * 1 + 8 * 10 * 8;
    CHECK(std::filesystem::file_size(path) == header + 2 * frame);
}

TEST_CASE("Binary writer rejects frames without bodies", "[binary][validation]") {
    eh::testing::TempDir dir;
    eh::BinarySnapshotWriter w(dir.file("x.ehs"));
    CHECK_THROWS_AS(w.write(SnapshotFrame{}), eh::ValidationError);
}

TEST_CASE("Binary reader rejects corrupt files", "[binary][validation]") {
    eh::testing::TempDir dir;

    SECTION("missing file") {
        CHECK_THROWS_AS(eh::BinarySnapshotReader(dir.file("nope.ehs")), eh::IoError);
    }

    SECTION("bad magic") {
        const auto path = dir.file("bad.ehs");
        std::ofstream(path, std::ios::binary) << "this is not a snapshot file at all";
        CHECK_THROWS_AS(eh::BinarySnapshotReader(path), eh::IoError);
    }

    SECTION("file shorter than the header") {
        const auto path = dir.file("short.ehs");
        std::ofstream(path, std::ios::binary) << "EHS";
        CHECK_THROWS_AS(eh::BinarySnapshotReader(path), eh::IoError);
    }

    SECTION("unsupported version") {
        const auto path = dir.file("v.ehs");
        { eh::BinarySnapshotWriter w(path); }
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(8);
        const std::uint32_t version = 99;
        f.write(reinterpret_cast<const char*>(&version), sizeof(version));
        f.close();
        CHECK_THROWS_AS(eh::BinarySnapshotReader(path), eh::IoError);
    }

    SECTION("truncated frame") {
        const auto path = dir.file("t.ehs");
        {
            eh::BinarySnapshotWriter w(path);
            w.write(make_frame(0, 8, 1));
            w.write(make_frame(1, 8, 1));
        }
        std::filesystem::resize_file(path, std::filesystem::file_size(path) - 10);
        eh::BinarySnapshotReader r(path);
        SnapshotFrame f;
        CHECK(r.read_next(f));  // first frame is intact
        CHECK_THROWS_AS(r.read_next(f), eh::IoError);
    }
}

namespace {

/// A frame whose bodies carry radii and have lost some ids, as after merges.
SnapshotFrame make_merged_frame(std::uint64_t step, std::size_t n, unsigned long long seed) {
    SnapshotFrame f = make_frame(step, n, seed);
    for (std::size_t i = 0; i < f.bodies.size(); ++i) f.bodies.radii()[i] = 0.01 * static_cast<double>(i + 1);
    std::vector<std::uint8_t> remove(n, 0);
    for (std::size_t i = 1; i < n; i += 3) remove[i] = 1;
    f.bodies.remove_flagged(remove);
    return f;
}

}  // namespace

TEST_CASE("A17: v2 round-trips frames with different body counts, ids and radii", "[binary][A17]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("var.ehs");
    const SnapshotFrame f0 = make_frame(0, 30, 3);
    const SnapshotFrame f1 = make_merged_frame(5, 30, 4);
    const SnapshotFrame f2 = make_merged_frame(9, 7, 5);
    REQUIRE(f1.bodies.size() < f0.bodies.size());
    REQUIRE(f1.bodies.id(1) == 2);  // ids have gaps
    {
        eh::BinarySnapshotWriter w(path);
        w.write(f0);
        w.write(f1);
        w.write(f2);
    }
    eh::BinarySnapshotReader r(path);
    CHECK(r.body_count() == 0);
    SnapshotFrame got;
    for (const SnapshotFrame* expected : {&f0, &f1, &f2}) {
        REQUIRE(r.read_next(got));
        require_same(got, *expected);
    }
    CHECK_FALSE(r.read_next(got));
}

TEST_CASE("A17: a v1 file written by v0.1 still reads", "[binary][A17]") {
    eh::BinarySnapshotReader r(std::filesystem::path(EH_TEST_DATA_DIR) / "v1_snapshot.ehs");
    CHECK(r.version() == 1);
    CHECK(r.body_count() == 3);

    SnapshotFrame f;
    REQUIRE(r.read_next(f));
    CHECK(f.step == 0);
    CHECK(f.time == 0.0);
    REQUIRE(f.bodies.size() == 3);
    for (std::size_t i = 0; i < 3; ++i) {
        CHECK(f.bodies.id(i) == i);  // v1 has no ids: 0..N-1
        CHECK(f.bodies.radius(i) == 0.0);
    }
    CHECK(f.bodies.mass(1) == 0.5);
    CHECK(f.bodies.px()[1] == 1.0);
    CHECK(f.bodies.py()[2] == 2.0);
    CHECK(f.bodies.pz()[0] == 0.0);
    CHECK(f.bodies.vx()[2] == 0.5);
    CHECK(f.bodies.vy()[1] == -1.0);
    CHECK(f.bodies.vz()[0] == 0.125);

    REQUIRE(r.read_next(f));
    CHECK(f.step == 10);
    CHECK(f.time == 0.1);
    CHECK(f.bodies.px()[0] == 0.0625);
    CHECK_FALSE(r.read_next(f));
}

TEST_CASE("A13: v3 round-trips the body kind", "[binary][A13]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("kinds.ehs");
    SnapshotFrame f = make_frame(4, 6, 8);
    f.bodies.set_kind(0, eh::BodyKind::BlackHole);
    f.bodies.set_kind(3, eh::BodyKind::BlackHole);
    { eh::BinarySnapshotWriter w(path); w.write(f); }
    eh::BinarySnapshotReader r(path);
    SnapshotFrame got;
    REQUIRE(r.read_next(got));
    require_same(got, f);
    CHECK(got.bodies.is_black_hole(0));
    CHECK_FALSE(got.bodies.is_black_hole(1));
    CHECK(got.bodies.is_black_hole(3));
}

TEST_CASE("A13: a v2 file written by v0.2 still reads", "[binary][A13]") {
    eh::BinarySnapshotReader r(std::filesystem::path(EH_TEST_DATA_DIR) / "v2_snapshot.ehs");
    CHECK(r.version() == 2);
    SnapshotFrame f;
    REQUIRE(r.read_next(f));
    REQUIRE(f.bodies.size() == 3);
    CHECK(f.step == 0);
    CHECK(f.bodies.id(2) == 2);
    CHECK(f.bodies.mass(0) == 3.0);
    CHECK(f.bodies.radius(0) == 0.25);
    CHECK(f.bodies.px()[2] == -2.0);
    CHECK(f.bodies.vz()[2] == -0.5);
    for (std::size_t i = 0; i < 3; ++i) CHECK(f.bodies.kind(i) == eh::BodyKind::Ordinary);

    REQUIRE(r.read_next(f));  // body 1 is gone: n changes and ids have a gap
    CHECK(f.step == 7);
    REQUIRE(f.bodies.size() == 2);
    CHECK(f.bodies.id(0) == 0);
    CHECK(f.bodies.id(1) == 2);
    CHECK(f.bodies.mass(0) == 4.0);
    CHECK(f.bodies.radius(0) == 0.3125);
    CHECK_FALSE(r.read_next(f));
}

TEST_CASE("v2 reader rejects hostile frames without allocating", "[binary][validation]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("evil.ehs");
    { eh::BinarySnapshotWriter w(path); w.write(make_frame(0, 4, 1)); }

    auto patch_count = [&](std::uint32_t n) {
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(20 + 8 + 8);  // header, step, time
        f.write(reinterpret_cast<const char*>(&n), sizeof(n));
    };

    SnapshotFrame f;
    patch_count(0xFFFFFFFFu);  // would need ~280 GB
    { eh::BinarySnapshotReader r(path); CHECK_THROWS_AS(r.read_next(f), eh::IoError); }
    patch_count(0);
    { eh::BinarySnapshotReader r(path); CHECK_THROWS_AS(r.read_next(f), eh::IoError); }
    patch_count(5);  // one more body than the file holds
    { eh::BinarySnapshotReader r(path); CHECK_THROWS_AS(r.read_next(f), eh::IoError); }

    // Repeated ids are rejected too.
    patch_count(4);
    {
        std::fstream file(path, std::ios::in | std::ios::out | std::ios::binary);
        file.seekp(20 + 8 + 8 + 8 + 4);  // the second id
        const std::uint32_t zero = 0;
        file.write(reinterpret_cast<const char*>(&zero), sizeof(zero));
    }
    { eh::BinarySnapshotReader r(path); CHECK_THROWS_AS(r.read_next(f), eh::IoError); }
}

TEST_CASE("CSV rows carry the stable id", "[csv]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("ids.csv");
    const SnapshotFrame f = make_merged_frame(3, 9, 2);
    { eh::CsvSnapshotWriter w(path); w.write(f); }
    const auto lines = read_lines(path);
    REQUIRE(lines.size() == 1 + f.bodies.size());
    for (std::size_t i = 0; i < f.bodies.size(); ++i) {
        std::istringstream row(lines[1 + i]);
        std::string step, time, id;
        std::getline(row, step, ',');
        std::getline(row, time, ',');
        std::getline(row, id, ',');
        CHECK(std::stoul(id) == f.bodies.id(i));
    }
}
