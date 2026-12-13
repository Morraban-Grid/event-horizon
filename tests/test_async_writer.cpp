#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

#include "core/error.hpp"
#include "core/spsc_queue.hpp"
#include "io/async_writer.hpp"
#include "io/binary_snapshot.hpp"
#include "random_helpers.hpp"
#include "temp_dir.hpp"

using eh::AsyncSnapshotWriter;
using eh::SnapshotFrame;
using eh::SnapshotSink;

namespace {

/// Records the frames it receives. Shared state is only touched by the writer
/// thread; tests read it after close(), which joins that thread.
struct Recorder {
    std::vector<std::uint64_t> steps;
    std::vector<double> first_mass;
    std::size_t flushes = 0;
    std::chrono::microseconds delay{0};
    long fail_at = -1;  // throw on the n-th write (0-based), -1 = never
};

class RecordingSink : public SnapshotSink {
public:
    explicit RecordingSink(Recorder& r) : r_(r) {}
    void write(const SnapshotFrame& f) override {
        if (r_.fail_at >= 0 && static_cast<long>(r_.steps.size()) == r_.fail_at) {
            throw eh::IoError("disk full");
        }
        if (r_.delay.count() > 0) std::this_thread::sleep_for(r_.delay);
        r_.steps.push_back(f.step);
        r_.first_mass.push_back(f.bodies.mass(0));
    }
    void flush() override { ++r_.flushes; }

private:
    Recorder& r_;
};

}  // namespace

TEST_CASE("SPSC queue transfers values in order between two threads", "[spsc]") {
    eh::SpscQueue<int> q(16);
    constexpr int kCount = 200000;

    std::thread producer([&] {
        for (int i = 0; i < kCount; ++i) {
            while (!q.try_push(i)) std::this_thread::yield();
        }
    });

    int expected = 0;
    while (expected < kCount) {
        int v = -1;
        if (q.try_pop(v)) {
            REQUIRE(v == expected);
            ++expected;
        } else {
            std::this_thread::yield();
        }
    }
    producer.join();
}

TEST_CASE("SPSC queue honours its capacity", "[spsc]") {
    eh::SpscQueue<int> q(3);
    CHECK(q.capacity() == 3);
    CHECK(q.try_push(1));
    CHECK(q.try_push(2));
    CHECK(q.try_push(3));
    CHECK_FALSE(q.try_push(4));

    int v = 0;
    CHECK(q.try_pop(v));
    CHECK(v == 1);
    CHECK(q.try_push(4));  // wraps around
    CHECK(q.try_pop(v));
    CHECK(v == 2);
    CHECK(q.try_pop(v));
    CHECK(v == 3);
    CHECK(q.try_pop(v));
    CHECK(v == 4);
    CHECK_FALSE(q.try_pop(v));
}

TEST_CASE("Async writer delivers every frame in order", "[async]") {
    Recorder rec;
    rec.delay = std::chrono::microseconds(200);  // slow sink forces back-pressure
    {
        AsyncSnapshotWriter w(std::make_unique<RecordingSink>(rec), 10, 3);
        const auto bodies = eh::testing::make_cluster(10, 5);
        for (std::uint64_t i = 0; i < 200; ++i) w.write(i, 0.01 * static_cast<double>(i), bodies);
        w.close();
    }
    REQUIRE(rec.steps.size() == 200);
    for (std::uint64_t i = 0; i < 200; ++i) CHECK(rec.steps[i] == i);
    CHECK(rec.flushes == 1);
}

TEST_CASE("Async writer copies the state at the time of the call", "[async]") {
    Recorder rec;
    {
        AsyncSnapshotWriter w(std::make_unique<RecordingSink>(rec), 2, 4);
        eh::Bodies b;
        b.add(1.0, {}, {});
        b.add(2.0, {}, {});
        for (int i = 0; i < 20; ++i) {
            b.masses()[0] = 100.0 + i;  // mutate right after queuing
            w.write(static_cast<std::uint64_t>(i), 0.0, b);
        }
        w.close();
    }
    REQUIRE(rec.first_mass.size() == 20);
    for (int i = 0; i < 20; ++i) CHECK(rec.first_mass[static_cast<std::size_t>(i)] == 100.0 + i);
}

TEST_CASE("Closing flushes pending frames and is idempotent", "[async]") {
    Recorder rec;
    AsyncSnapshotWriter w(std::make_unique<RecordingSink>(rec), 4, 8);
    const auto bodies = eh::testing::make_cluster(4, 1);
    for (std::uint64_t i = 0; i < 5; ++i) w.write(i, 0.0, bodies);
    CHECK_NOTHROW(w.close());
    CHECK_NOTHROW(w.close());
    CHECK(rec.steps.size() == 5);
    CHECK(rec.flushes == 1);
    CHECK_THROWS_AS(w.write(5, 0.0, bodies), eh::Error);  // closed
}

TEST_CASE("The destructor flushes without an explicit close", "[async]") {
    Recorder rec;
    {
        AsyncSnapshotWriter w(std::make_unique<RecordingSink>(rec), 4, 8);
        const auto bodies = eh::testing::make_cluster(4, 1);
        for (std::uint64_t i = 0; i < 7; ++i) w.write(i, 0.0, bodies);
    }
    CHECK(rec.steps.size() == 7);
}

TEST_CASE("A sink failure is reported to the producer without deadlock", "[async][validation]") {
    Recorder rec;
    rec.fail_at = 2;
    AsyncSnapshotWriter w(std::make_unique<RecordingSink>(rec), 4, 2);
    const auto bodies = eh::testing::make_cluster(4, 1);

    bool failed = false;
    try {
        // Many more frames than slots: the producer must not block forever.
        for (std::uint64_t i = 0; i < 1000; ++i) w.write(i, 0.0, bodies);
        w.close();
    } catch (const eh::IoError& e) {
        failed = true;
        CHECK(std::string(e.what()) == "disk full");
    }
    CHECK(failed);
    CHECK(rec.steps.size() == 2);  // nothing written after the failure
}

TEST_CASE("Async writer rejects a missing sink", "[async][validation]") {
    CHECK_THROWS_AS(AsyncSnapshotWriter(nullptr, 4, 2), eh::ValidationError);
}

TEST_CASE("Async writer feeds a real binary file", "[async][binary]") {
    eh::testing::TempDir dir;
    const auto path = dir.file("async.ehs");
    {
        AsyncSnapshotWriter w(std::make_unique<eh::BinarySnapshotWriter>(path, 32), 32, 4);
        auto bodies = eh::testing::make_cluster(32, 9);
        for (std::uint64_t i = 0; i < 50; ++i) {
            bodies.px()[0] = static_cast<double>(i);
            w.write(i, static_cast<double>(i), bodies);
        }
        w.close();
    }

    eh::BinarySnapshotReader r(path);
    SnapshotFrame f;
    std::uint64_t count = 0;
    while (r.read_next(f)) {
        CHECK(f.step == count);
        CHECK(f.bodies.px()[0] == static_cast<double>(count));
        ++count;
    }
    CHECK(count == 50);
}
