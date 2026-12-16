// Spec 004, milestone 3: the viewer session (controls, selection, HUD), without any window.

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <set>
#include <string>

#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "temp_dir.hpp"
#include "view/session.hpp"

using namespace eh;
using namespace eh::view;

namespace {

/// Five frames of a heavy body (id 0) and a light one (id 1) that merges away in frame 4.
struct Recording {
    eh::testing::TempDir dir;
    std::filesystem::path path = dir.file("snapshots.ehs");

    explicit Recording(const std::string& diagnostics = {}) {
        BinarySnapshotWriter w(path);
        for (int k = 0; k < 5; ++k) {
            SnapshotFrame f;
            f.step = static_cast<std::uint64_t>(10 * k);
            f.time = 0.5 * k;
            f.bodies.add(10.0, {0, 0, 0}, {}, 0.2);
            if (k < 4) f.bodies.add(1.0, {0, 2.0, 0.3 * k}, {3, 4, 0}, 0.2);
            w.write(f);
        }
        w.flush();
        if (!diagnostics.empty()) std::ofstream(dir.file("diagnostics.csv")) << diagnostics;
    }
};

std::size_t sprite_of(const Scene& s, std::uint32_t id) {
    for (std::size_t k = 0; k < s.size(); ++k) if (s.id[k] == id) return k;
    FAIL("no sprite for id " << id);
    return 0;
}

}  // namespace

TEST_CASE("Session: playback keys drive the loaded frame", "[view][session][R10]") {
    Recording rec;
    Session s(rec.path, 640, 360);
    CHECK(s.hud().frame == 0);
    CHECK(s.hud().playing);
    s.update(0.07);  // 30 fps at speed 1
    CHECK(s.hud().frame == 2);
    CHECK(s.frame().step == 20);
    s.apply(Action::TogglePlay);
    s.update(10.0);
    CHECK(s.hud().frame == 2);
    s.apply(Action::Step);
    CHECK(s.hud().frame == 3);
    s.seek(1);
    CHECK(s.frame().step == 10);
    s.apply(Action::Faster);
    CHECK(s.hud().speed == 2.0);
    s.apply(Action::Slower);
    s.apply(Action::Slower);
    CHECK(s.hud().speed == 0.5);
    s.apply(Action::Restart);
    CHECK(s.hud().frame == 0);
    s.update(100.0);
    CHECK(s.hud().frame == 4);
    CHECK_FALSE(s.hud().playing);
    s.apply(Action::TogglePlay);  // at the end: play again
    CHECK(s.hud().frame == 0);
    CHECK(s.hud().playing);
}

TEST_CASE("Session: selection, follow and a followed body that merges away", "[view][session][R12]") {
    Recording rec;
    Session s(rec.path, 640, 360);
    s.apply(Action::TogglePlay);
    s.apply(Action::FollowSelected);  // nothing selected: no change
    CHECK(s.hud().target == "centre of mass");

    const std::size_t k = sprite_of(s.scene(), 1);
    s.click(s.scene().x[k], s.scene().y[k]);
    REQUIRE(s.hud().selected.has_value());
    CHECK(s.hud().selected->id == 1);
    CHECK(s.hud().selected->mass == 1.0);
    CHECK(s.hud().selected->speed == Catch::Approx(5.0));

    s.apply(Action::FollowSelected);
    CHECK(s.hud().target == "body 1");
    const std::size_t followed = sprite_of(s.scene(), 1);
    CHECK(s.scene().x[followed] == Catch::Approx(320.0));
    CHECK(s.scene().y[followed] == Catch::Approx(180.0));

    s.seek(4);
    CHECK(s.hud().target == "body 1 (gone: centre of mass)");
    CHECK_FALSE(s.hud().selected.has_value());

    s.click(1.0, 1.0);
    CHECK_FALSE(s.hud().selected.has_value());
}

TEST_CASE("Session: orbit, pan, zoom and re-framing", "[view][session][R4]") {
    Recording rec;
    Session s(rec.path, 640, 360);
    s.apply(Action::TogglePlay);
    const Camera start = s.camera();
    s.orbit_drag(100.0, 20.0);
    CHECK(s.camera().yaw == Catch::Approx(start.yaw - 0.5));
    CHECK(s.camera().pitch == Catch::Approx(start.pitch + 0.1));
    s.scroll(2.0);
    CHECK(s.camera().distance == Catch::Approx(start.distance * 0.81));

    // Panning moves the point at the target with the pointer, and survives updates.
    s.apply(Action::TargetOrigin);
    const std::size_t before = sprite_of(s.scene(), 0);
    REQUIRE(s.scene().x[before] == Catch::Approx(320.0));
    s.pan_drag(50.0, -30.0);
    s.update(0.0);
    const std::size_t after = sprite_of(s.scene(), 0);
    CHECK(s.scene().x[after] == Catch::Approx(370.0));
    CHECK(s.scene().y[after] == Catch::Approx(150.0));

    s.apply(Action::Reframe);
    CHECK(s.hud().target == "centre of mass");
    CHECK(s.camera().distance == Catch::Approx(start.distance));
    s.apply(Action::ToggleOrthographic);
    CHECK(s.camera().orthographic);
    s.apply(Action::TargetMostMassive);
    CHECK(s.hud().target == "most massive body");
}

TEST_CASE("Session: resizing, high DPI and a minimised window", "[view][session][R14]") {
    Recording rec;
    Session s(rec.path, 640, 360);
    s.resize(1280, 720, 2.0);
    CHECK(s.scene().width == 1280);
    CHECK(s.render_image().height == 720);
    s.resize(0, 0);
    CHECK(s.scene().width == 1280);
}

TEST_CASE("Session: the HUD reads diagnostics.csv when there is one", "[view][session][R11]") {
    SECTION("without the file") {
        Recording rec;
        Session s(rec.path, 320, 180);
        CHECK_FALSE(s.hud().has_diagnostics);
        CHECK(s.hud().warning.empty());
    }
    SECTION("post-Newtonian columns") {
        Recording rec("step,energy_drift,bodies,d_over_rs,v_over_c\n0,0,2,50,0.1\n30,0.25,2,9,0.2\n40,0.5,1,inf,0.4\n");
        Session s(rec.path, 320, 180);
        s.apply(Action::TogglePlay);
        s.seek(2);  // step 20: the newest row at or before it is step 0
        CHECK(s.hud().energy_drift == 0.0);
        CHECK_FALSE(s.hud().d_over_rs_bad);
        s.seek(3);
        CHECK(s.hud().energy_drift == 0.25);
        CHECK(s.hud().d_over_rs_bad);
        CHECK_FALSE(s.hud().v_over_c_bad);
        s.seek(4);
        CHECK(s.hud().merges == 1);
        CHECK_FALSE(s.hud().d_over_rs_bad);
        CHECK(s.hud().v_over_c_bad);
    }
    SECTION("Newtonian columns, found by name") {
        Recording rec("bodies,step,extra,energy_drift\n2,0,x,0.125\n");
        Session s(rec.path, 320, 180);
        CHECK(s.hud().energy_drift == 0.125);
        CHECK_FALSE(s.hud().d_over_rs.has_value());
    }
    SECTION("a malformed file is a warning, not a failure") {
        Recording rec("step,energy_drift,bodies\n0,banana,2\n");
        Session s(rec.path, 320, 180);
        CHECK_FALSE(s.hud().has_diagnostics);
        CHECK(s.hud().warning.find("malformed") != std::string::npos);
    }
}

TEST_CASE("Session: requests, help and the bindings table", "[view][session][R13]") {
    Recording rec;
    Session s(rec.path, 320, 180);
    CHECK_FALSE(s.take_screenshot_request());
    s.apply(Action::SaveScreenshot);
    CHECK(s.take_screenshot_request());
    CHECK_FALSE(s.take_screenshot_request());
    s.apply(Action::ToggleHelp);
    CHECK(s.help_visible());
    s.apply(Action::Quit);
    CHECK(s.quit_requested());

    std::set<std::string> keys;
    std::set<Action> actions;
    const std::string help = controls_help();
    for (const KeyBinding& b : key_bindings()) {
        keys.insert(b.key);
        actions.insert(b.action);
        CHECK(help.find(b.description) != std::string::npos);
    }
    CHECK(keys.size() == key_bindings().size());
    CHECK(actions.size() == key_bindings().size());
}

TEST_CASE("Saved screenshots never overwrite a file", "[view][session][R16]") {
    eh::testing::TempDir dir;
    CHECK(unused_screenshot_path(dir.path(), 7) == dir.file("event-horizon-7.png"));
    std::ofstream(dir.file("event-horizon-7.png")) << "x";
    CHECK(unused_screenshot_path(dir.path(), 7) == dir.file("event-horizon-7-2.png"));
}
