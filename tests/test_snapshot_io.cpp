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
    CHECK(lines[0] == "step,time,id,mass,x,y,z,vx,vy,vz");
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
        REQUIRE(v.size() == 7);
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
        eh::BinarySnapshotWriter w(path, 64);
        w.write(f0);
        w.write(f1);
        w.write(f2);
        w.flush();
    }

    eh::BinarySnapshotReader r(path);
    CHECK(r.body_count() == 64);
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
    { eh::BinarySnapshotWriter w(path, 4); }
    eh::BinarySnapshotReader r(path);
    SnapshotFrame f;
    CHECK_FALSE(r.read_next(f));
}

TEST_CASE("Binary format has the documented size", "[binary]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("size.ehs");
    {
        eh::BinarySnapshotWriter w(path, 10);
        w.write(make_frame(0, 10, 1));
        w.write(make_frame(1, 10, 1));
    }
    const std::size_t header = 20;
    const std::size_t frame = 8 + 8 + 7 * 10 * 8;
    CHECK(std::filesystem::file_size(path) == header + 2 * frame);
}

TEST_CASE("Binary writer rejects frames with the wrong body count", "[binary][validation]") {
    eh::testing::TempDir dir;
    eh::BinarySnapshotWriter w(dir.file("x.ehs"), 5);
    CHECK_THROWS_AS(w.write(make_frame(0, 4, 1)), eh::ValidationError);
    CHECK_THROWS_AS(eh::BinarySnapshotWriter(dir.file("y.ehs"), 0), eh::ValidationError);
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
        { eh::BinarySnapshotWriter w(path, 2); }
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
            eh::BinarySnapshotWriter w(path, 8);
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
