// Spec 004, milestone 5: live mode (R2, R3, R10, N3, N4, N6, A14, A16).

#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <functional>
#include <iterator>
#include <thread>
#include <vector>

#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "temp_dir.hpp"
#include "view/live_source.hpp"
#include "view/session.hpp"
#include "view/triple_buffer.hpp"

using namespace eh;
using namespace eh::view;

TEST_CASE("Triple buffer: nothing to acquire until something is published", "[view][live]") {
    TripleBuffer<int> buffer;
    CHECK_FALSE(buffer.acquire());
    buffer.back() = 7;
    CHECK_FALSE(buffer.acquire());
    buffer.publish();
    REQUIRE(buffer.acquire());
    CHECK(buffer.front() == 7);
    CHECK_FALSE(buffer.acquire());  // the same value is not delivered twice
    CHECK(buffer.front() == 7);
}

TEST_CASE("Triple buffer: the latest value wins", "[view][live]") {
    TripleBuffer<int> buffer;
    for (int i = 1; i <= 10; ++i) {
        buffer.back() = i;
        buffer.publish();
    }
    REQUIRE(buffer.acquire());
    CHECK(buffer.front() == 10);
    CHECK_FALSE(buffer.acquire());
}

TEST_CASE("Triple buffer: concurrent values are whole, increasing and end with the last", "[view][live][stress]") {
    for (const bool slow_consumer : {false, true}) {
        INFO("slow consumer: " << slow_consumer);
        using Value = std::array<std::uint64_t, 32>;
        TripleBuffer<Value> buffer;
        constexpr std::uint64_t kLast = 200000;
        std::thread producer([&] {
            for (std::uint64_t i = 1; i <= kLast; ++i) {
                buffer.back().fill(i);
                buffer.publish();
            }
        });
        std::uint64_t seen = 0;
        bool whole = true, increasing = true;
        while (seen != kLast && whole && increasing) {
            if (!buffer.acquire()) {
                std::this_thread::yield();
                continue;
            }
            const Value& v = buffer.front();
            for (std::uint64_t x : v) whole = whole && x == v[0];
            increasing = v[0] > seen;
            seen = v[0];
            if (slow_consumer) std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        producer.join();
        CHECK(whole);
        CHECK(increasing);
        CHECK(seen == kLast);
    }
}

namespace {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

Scenario orbit(const std::string& simulation) {
    return parse_scenario("[simulation]\n" + simulation +
                          "\n[[body]]\nmass = 1.0\nposition = [-0.5,0,0]\nvelocity = [0,-0.707,0]\n"
                          "[[body]]\nmass = 1.0\nposition = [0.5,0,0]\nvelocity = [0,0.707,0]\n");
}

/// A run that would take hours: it only ends because somebody stops it.
Scenario endless() {
    return orbit("integrator = \"velocity_verlet\"\ndt = 1e-4\nsteps = 2000000000\n"
                 "output_interval = 100000000\ndiagnostics_interval = 100000000");
}

RunOptions into(const std::filesystem::path& dir) {
    RunOptions options;
    options.output_dir = dir;
    options.write_csv = false;
    return options;
}

bool eventually(const std::function<bool()>& condition) {
    const auto deadline = Clock::now() + 30s;
    while (!condition()) {
        if (Clock::now() > deadline) return false;
        std::this_thread::sleep_for(1ms);
    }
    return true;
}

std::string bytes_of(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

}  // namespace

TEST_CASE("R2: an observed run writes the same bytes as a headless one", "[view][live]") {
    const std::array<std::string, 4> cases{
        "integrator = \"velocity_verlet\"\ndt = 1e-3\nsteps = 500\noutput_interval = 37",
        "integrator = \"hermite4\"\ndt = 1e-3\nsteps = 500\noutput_interval = 37",
        "integrator = \"hermite4\"\ntime_step = \"adaptive\"\ndt = 1e-2\nend_time = 2.0\noutput_time_interval = 0.3",
        "integrator = \"pn_verlet\"\nspeed_of_light = 100.0\ndt = 1e-3\nsteps = 500\noutput_interval = 37"};
    for (const std::string& text : cases) {
        INFO(text);
        eh::testing::TempDir dir;
        RunOptions headless;
        headless.output_dir = dir.file("headless");
        const RunResult expected = run_simulation(orbit(text), headless);

        RunOptions observed;
        observed.output_dir = dir.file("live");
        LiveSource live(orbit(text), observed);
        live.start();
        REQUIRE(eventually([&] { return live.state() == LiveSource::State::Finished; }));
        CHECK(live.result().steps_taken == expected.steps_taken);
        CHECK_FALSE(live.result().stopped);
        for (const char* name : {"snapshots.ehs", "snapshots.csv", "diagnostics.csv"}) {
            INFO(name);
            const std::string want = bytes_of(dir.file("headless") / name);
            CHECK_FALSE(want.empty());
            CHECK(bytes_of(dir.file("live") / name) == want);
        }
        // The last state is always delivered.
        SnapshotFrame frame;
        REQUIRE(live.next(frame));
        CHECK(frame.step == expected.steps_taken);
        CHECK(frame.time == expected.final_time);
        CHECK_FALSE(live.next(frame));
    }
}

TEST_CASE("R3: a live source cannot seek", "[view][live]") {
    eh::testing::TempDir dir;
    LiveSource live(endless(), into(dir.path()));
    CHECK_FALSE(live.seekable());
    CHECK(live.frame_count() == 0);
    CHECK_THROWS_AS(live.seek(0), ValidationError);
}

TEST_CASE("A16: stopping a live run takes under a second and leaves valid files", "[view][live][A16]") {
    for (const bool paused : {false, true}) {
        INFO("paused: " << paused);
        eh::testing::TempDir dir;
        LiveSource live(endless(), into(dir.path()));
        live.set_paused(paused);
        live.start();
        SnapshotFrame frame;
        REQUIRE(eventually([&] { return live.next(frame); }));
        std::this_thread::sleep_for(100ms);

        const auto before = Clock::now();
        live.stop();
        CHECK(Clock::now() - before < 1s);
        REQUIRE(live.state() == LiveSource::State::Finished);
        CHECK(live.result().stopped);

        BinarySnapshotReader reader(dir.file("snapshots.ehs"));
        SnapshotFrame stored;
        std::vector<std::uint64_t> steps;
        while (reader.read_next(stored)) {
            CHECK(stored.bodies.size() == 2);
            steps.push_back(stored.step);
        }
        REQUIRE_FALSE(steps.empty());
        CHECK(steps.front() == 0);
        CHECK(steps.back() == live.result().steps_taken);
    }
}

TEST_CASE("R10: a paused simulation does not advance, and steps one at a time", "[view][live]") {
    eh::testing::TempDir dir;
    LiveSource live(endless(), into(dir.path()));
    live.set_paused(true);
    live.start();
    SnapshotFrame frame;
    REQUIRE(eventually([&] { return live.next(frame); }));
    CHECK(frame.step == 0);
    std::this_thread::sleep_for(200ms);
    CHECK_FALSE(live.next(frame));

    for (std::uint64_t expected = 1; expected <= 3; ++expected) {
        live.step_once();
        REQUIRE(eventually([&] { return live.next(frame); }));
        CHECK(frame.step == expected);
        std::this_thread::sleep_for(50ms);
        CHECK_FALSE(live.next(frame));
    }

    live.set_paused(false);
    REQUIRE(eventually([&] { return live.next(frame) && frame.step > 1000; }));
}

TEST_CASE("R2: a run that fails reports why", "[view][live]") {
    eh::testing::TempDir dir;
    std::ofstream(dir.file("taken")) << "a file, not a directory";
    LiveSource live(endless(), into(dir.file("taken") / "out"));
    live.start();
    REQUIRE(eventually([&] { return live.state() == LiveSource::State::Failed; }));
    CHECK_FALSE(live.error().empty());
}

TEST_CASE("A14: a 30 fps consumer costs the simulation no steps", "[view][live][A14][perf]") {
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
    constexpr auto kDuration = 2s;  // the protocol is what matters here, and the rerun is slow
#else
    constexpr auto kDuration = 10s;
#endif
    eh::testing::TempDir dir;
    LiveSource live(endless(), into(dir.file("live")));
    live.start();

    SnapshotFrame frame;
    std::vector<std::uint64_t> shown;
    const auto end = Clock::now() + kDuration;
    while (Clock::now() < end) {
        if (live.next(frame)) shown.push_back(frame.step);
        std::this_thread::sleep_for(33ms);
    }
    live.stop();
    REQUIRE(live.state() == LiveSource::State::Finished);

    REQUIRE(shown.size() > 10);
    CHECK(std::adjacent_find(shown.begin(), shown.end(), std::greater_equal<>()) == shown.end());

    // Every step was integrated: a headless run of as many steps ends in the same bits.
    Scenario again = endless();
    again.steps = live.result().steps_taken;
    const RunResult headless = run_simulation(std::move(again), into(dir.file("headless")));
    CHECK(headless.steps_taken == live.result().steps_taken);
    const Bodies& a = headless.final_bodies;
    const Bodies& b = live.result().final_bodies;
    CHECK(a.px() == b.px());
    CHECK(a.py() == b.py());
    CHECK(a.vx() == b.vx());
    CHECK(a.vy() == b.vy());
    WARN("A14 measured: " << live.result().steps_taken << " steps, " << shown.size() << " frames shown");
}

namespace {

/// Calls update() until the HUD satisfies `condition`.
bool update_until(Session& session, const std::function<bool(const HudModel&)>& condition) {
    return eventually([&] {
        session.update(0.0);
        return condition(session.hud());
    });
}

}  // namespace

TEST_CASE("R10: pausing a live view freezes the display and not the simulation", "[view][live][session]") {
    eh::testing::TempDir dir;
    Session session(std::make_unique<LiveSource>(endless(), into(dir.path())), false, 320, 180);
    CHECK(session.hud().simulation == "starting");
    CHECK(session.hud().bodies == 2);  // the initial state is there before the run starts
    session.start();
    REQUIRE(update_until(session, [](const HudModel& h) { return h.step > 0; }));

    session.apply(Action::TogglePlay);
    const std::uint64_t frozen = session.hud().step;
    CHECK_FALSE(session.hud().playing);
    for (int i = 0; i < 10; ++i) {
        std::this_thread::sleep_for(10ms);
        session.update(0.0);
        CHECK(session.hud().step == frozen);
    }
    CHECK(session.hud().simulation == "running");

    session.apply(Action::Step);  // one displayed frame: the newest one
    REQUIRE(update_until(session, [&](const HudModel& h) { return h.step > frozen; }));
    const std::uint64_t stepped = session.hud().step;
    std::this_thread::sleep_for(50ms);
    session.update(0.0);
    CHECK(session.hud().step == stepped);

    session.apply(Action::TogglePlay);
    REQUIRE(update_until(session, [&](const HudModel& h) { return h.step > stepped; }));
    CHECK_NOTHROW(session.finish());
    CHECK(session.hud().simulation == "finished");
}

TEST_CASE("R10: with pause-sim, pausing holds the simulation and Step advances it by one", "[view][live][session]") {
    eh::testing::TempDir dir;
    Session session(std::make_unique<LiveSource>(endless(), into(dir.path())), true, 320, 180);
    session.start();
    REQUIRE(update_until(session, [](const HudModel& h) { return h.step > 0; }));

    session.apply(Action::TogglePlay);
    CHECK(session.hud().simulation == "paused");
    std::this_thread::sleep_for(200ms);
    session.update(0.0);
    const std::uint64_t held = session.hud().step;
    std::this_thread::sleep_for(100ms);
    session.update(0.0);
    CHECK(session.hud().step == held);

    session.apply(Action::Step);
    REQUIRE(update_until(session, [&](const HudModel& h) { return h.step != held; }));
    CHECK(session.hud().step == held + 1);
}

TEST_CASE("R11: a live view reports merges and the 1PN validity indicators", "[view][live][session]") {
    eh::testing::TempDir dir;
    Scenario scenario = parse_scenario(
        "[simulation]\nintegrator = \"pn_verlet\"\nspeed_of_light = 100.0\ndt = 1e-4\nsteps = 400\n"
        "collisions = true\ndiagnostics_interval = 1\noutput_interval = 400\n"
        "[[body]]\nmass = 100.0\nposition = [0,0,0]\nblack_hole = true\n"
        "[[body]]\nmass = 0.01\nposition = [0.1,0,0]\nvelocity = [-10,0,0]\nradius = 0.01\n"
        "[[body]]\nmass = 0.01\nposition = [3,0,0]\nvelocity = [0,5.7,0]\nradius = 0.01\n");
    Session session(std::make_unique<LiveSource>(std::move(scenario), into(dir.path())), false, 320, 180);
    session.start();
    REQUIRE(update_until(session, [](const HudModel& h) { return h.simulation == "finished"; }));
    session.update(0.0);
    const HudModel h = session.hud();
    CHECK(h.step == 400);
    CHECK(h.has_diagnostics);
    CHECK(h.merges == 1);
    CHECK(h.bodies == 2);
    CHECK(h.d_over_rs.has_value());
    CHECK(h.v_over_c.has_value());
}

TEST_CASE("R2: a failed live run is shown in the HUD and reported by finish()", "[view][live][session]") {
    eh::testing::TempDir dir;
    std::ofstream(dir.file("taken")) << "a file, not a directory";
    Session session(std::make_unique<LiveSource>(endless(), into(dir.file("taken") / "out")), false, 320, 180);
    session.start();
    REQUIRE(update_until(session, [](const HudModel& h) { return h.simulation == "failed"; }));
    CHECK_FALSE(session.hud().warning.empty());
    CHECK_THROWS_AS(session.finish(), Error);
}
