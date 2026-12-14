// Spec 004, milestone 1: frame sources, camera, scene, picking and playback (R1 to R6, R10,
// R12, A1 to A6, A15).

#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <numbers>
#include <random>
#include <set>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "io/scenario.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"
#include "view/camera.hpp"
#include "view/frame_source.hpp"
#include "view/playback.hpp"
#include "view/scene.hpp"

using namespace eh;
using namespace eh::view;

namespace {

std::filesystem::path data(const char* name) { return std::filesystem::path(EH_TEST_DATA_DIR) / name; }
std::filesystem::path scenario_file(const char* name) {
    return std::filesystem::path(EH_SCENARIOS_DIR) / (std::string(name) + ".toml");
}

Camera front_camera(double distance = 10.0) {
    Camera c;
    c.yaw = 0.0;
    c.pitch = 0.0;
    c.distance = distance;
    c.fov_y = 1.0;
    return c;
}

}  // namespace

TEST_CASE("A1: replay reads every snapshot version like the reader does", "[view][A1]") {
    eh::testing::TempDir dir;
    // Version 3 is written by the current writer.
    {
        BinarySnapshotWriter w(dir.file("v3.ehs"));
        SnapshotFrame f;
        for (std::uint64_t k = 0; k < 3; ++k) {
            f.step = k;
            f.time = 0.5 * static_cast<double>(k);
            f.bodies = Bodies{};
            f.bodies.add(1.0, {0, 0, 0}, {}, 0.0, BodyKind::BlackHole);
            f.bodies.add(2.0, {static_cast<double>(k), 1, 0}, {}, 0.25);
            w.write(f);
        }
        w.flush();
    }
    for (const auto& path : {data("v1_snapshot.ehs"), data("v2_snapshot.ehs"), dir.file("v3.ehs")}) {
        INFO(path);
        ReplaySource source(path);
        BinarySnapshotReader reference(path);
        CHECK(source.version() == reference.version());
        std::size_t frames = 0;
        SnapshotFrame a, b;
        while (reference.read_next(b)) {
            REQUIRE(source.next(a));
            CHECK(a.step == b.step);
            CHECK(a.time == b.time);
            REQUIRE(a.bodies.size() == b.bodies.size());
            for (std::size_t i = 0; i < a.bodies.size(); ++i) {
                CHECK(a.bodies.id(i) == b.bodies.id(i));
                CHECK(a.bodies.position(i) == b.bodies.position(i));
                CHECK(a.bodies.kind(i) == b.bodies.kind(i));
            }
            ++frames;
        }
        CHECK_FALSE(source.next(a));
        CHECK(source.frame_count() == frames);
        CHECK(source.position() == frames);
    }
}

TEST_CASE("Replay seeks forwards and backwards and rejects bad indices", "[view][A1]") {
    ReplaySource source(data("v2_snapshot.ehs"));
    REQUIRE(source.frame_count() >= 2);
    SnapshotFrame first, again, last;
    REQUIRE(source.next(first));
    source.seek(source.frame_count() - 1);
    REQUIRE(source.next(last));
    CHECK(last.step > first.step);
    source.seek(0);
    REQUIRE(source.next(again));
    CHECK(again.step == first.step);
    CHECK_THROWS_AS(source.seek(source.frame_count()), ValidationError);
    CHECK_THROWS_AS(ReplaySource(data("nope.ehs")), IoError);
}

TEST_CASE("A2: replay across merges only ever loses bodies", "[view][A2]") {
    Scenario s = load_scenario(scenario_file("cold-collapse"));
    s.steps = std::min<std::size_t>(s.steps, 2000);
    eh::testing::TempDir dir;
    RunOptions options;
    options.output_dir = dir.path();
    options.write_csv = false;
    const RunResult r = run_simulation(std::move(s), options);
    REQUIRE(r.merges > 0);

    ReplaySource source(dir.file("snapshots.ehs"));
    SnapshotFrame frame;
    std::set<std::uint32_t> previous;
    bool first = true;
    bool lost_any = false;
    while (source.next(frame)) {
        std::set<std::uint32_t> now(frame.bodies.ids().begin(), frame.bodies.ids().end());
        if (!first) {
            CHECK(std::includes(previous.begin(), previous.end(), now.begin(), now.end()));
            lost_any = lost_any || now.size() < previous.size();
        }
        previous = std::move(now);
        first = false;
    }
    CHECK(lost_any);
}

TEST_CASE("A3: projection matches the analytic pixel coordinates", "[view][camera][A3]") {
    const int w = 800, h = 600;
    Camera c = front_camera(10.0);
    const double f = (0.5 * h) / std::tan(0.5 * c.fov_y);
    // Camera on +x looking at the origin: image right is +y, image up is +z.
    const Vec3 p{2.0, 3.0, -1.5};
    const Projected a = project(c, p, w, h);
    CHECK(a.in_front);
    CHECK(a.depth == Catch::Approx(8.0).epsilon(1e-12));
    CHECK(a.x == Catch::Approx(0.5 * w + f * 3.0 / 8.0).epsilon(1e-12));
    CHECK(a.y == Catch::Approx(0.5 * h + f * 1.5 / 8.0).epsilon(1e-12));

    c.orthographic = true;
    const Projected o = project(c, p, w, h);
    CHECK(o.x == Catch::Approx(0.5 * w + f / 10.0 * 3.0).epsilon(1e-12));
    CHECK(o.y == Catch::Approx(0.5 * h + f / 10.0 * 1.5).epsilon(1e-12));
    CHECK(o.scale == Catch::Approx(f / 10.0).epsilon(1e-12));

    // The target is always at the image centre, for any orientation.
    Camera g;
    g.target = {1.0, -2.0, 0.5};
    g.yaw = 2.1;
    g.pitch = -0.7;
    g.distance = 3.3;
    for (bool ortho : {false, true}) {
        g.orthographic = ortho;
        const Projected t = project(g, g.target, w, h);
        CHECK(std::abs(t.x - 0.5 * w) < 1e-9);
        CHECK(std::abs(t.y - 0.5 * h) < 1e-9);
    }
    // Behind the camera is flagged.
    CHECK_FALSE(project(front_camera(), {20.0, 0, 0}, w, h).in_front);
}

TEST_CASE("Camera controls: orbit clamps the pitch, zoom scales, pan moves the target", "[view][camera]") {
    Camera c;
    c.orbit(0.1, 10.0);
    CHECK(c.pitch < std::numbers::pi / 2);
    c.orbit(0.0, -100.0);
    CHECK(c.pitch > -std::numbers::pi / 2);
    c.distance = 4.0;
    c.zoom(0.5);
    CHECK(c.distance == 2.0);
    Camera f = front_camera();
    f.pan(1.0, 2.0);  // right is +y, up is +z
    CHECK(f.target.y == Catch::Approx(1.0));
    CHECK(f.target.z == Catch::Approx(2.0));
}

TEST_CASE("Follow targets and the fallback", "[view][camera][A3]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {});
    b.add(3.0, {4, 0, 0}, {});  // id 1, the most massive
    b.add(0.0, {0, 8, 0}, {});
    CHECK(resolve_target(b, TargetMode::Origin) == Vec3{});
    CHECK(resolve_target(b, TargetMode::CenterOfMass) == Vec3{3.0, 0.0, 0.0});
    CHECK(resolve_target(b, TargetMode::MostMassive) == Vec3{4, 0, 0});
    bool fell = true;
    CHECK(resolve_target(b, TargetMode::BodyId, 2, &fell) == Vec3{0, 8, 0});
    CHECK_FALSE(fell);
    CHECK(resolve_target(b, TargetMode::BodyId, 99, &fell) == Vec3{3.0, 0.0, 0.0});
    CHECK(fell);

    Bodies massless;
    massless.add(0.0, {0, 0, 0}, {});
    massless.add(0.0, {2, 0, 0}, {});
    CHECK(resolve_target(massless, TargetMode::CenterOfMass) == Vec3{1, 0, 0});

    // Followed body at the image centre, whatever the camera.
    Camera c;
    c.yaw = 1.0;
    c.target = resolve_target(b, TargetMode::BodyId, 1);
    const Projected p = project(c, b.position(1), 640, 480);
    CHECK(std::abs(p.x - 320.0) < 1e-9);
    CHECK(std::abs(p.y - 240.0) < 1e-9);
}

TEST_CASE("A6: culling matches a brute-force check on 10,000 random bodies", "[view][scene][A6]") {
    std::mt19937_64 rng(5);
    std::uniform_real_distribution<double> u(-20.0, 20.0);
    std::uniform_real_distribution<double> ur(0.0, 0.5);
    Bodies b;
    for (int i = 0; i < 10000; ++i) b.add(1.0 + (i % 7), {u(rng), u(rng), u(rng)}, {}, ur(rng));
    Camera cam;
    cam.distance = 15.0;
    cam.yaw = 0.8;
    cam.pitch = 0.3;
    SceneOptions opt;
    opt.width = 640;
    opt.height = 360;
    Scene scene;
    build_scene(b, cam, opt, scene);

    std::set<std::uint32_t> expected;
    Vec3 f, r, up;
    cam.basis(f, r, up);
    const double focal = 0.5 * opt.height / std::tan(0.5 * cam.fov_y);
    for (std::size_t i = 0; i < b.size(); ++i) {
        const Vec3 d = b.position(i) - cam.eye();
        const double depth = dot(d, f);
        if (depth <= kNearFraction * cam.distance) continue;
        const double x = 0.5 * opt.width + focal * dot(d, r) / depth;
        const double y = 0.5 * opt.height - focal * dot(d, up) / depth;
        const double rad = std::max(opt.min_pixels, b.radius(i) * focal / depth);
        if (x + rad < 0 || x - rad > opt.width || y + rad < 0 || y - rad > opt.height) continue;
        expected.insert(b.id(i));
    }
    const std::set<std::uint32_t> got(scene.id.begin(), scene.id.end());
    CHECK(got == expected);
    CHECK(got.size() < b.size());
    CHECK(got.size() > 100);
    // Far to near.
    for (std::size_t k = 1; k < scene.size(); ++k) CHECK(scene.depth[k - 1] >= scene.depth[k]);
}

TEST_CASE("Sprites: minimum size, kinds and the mass colour ramp", "[view][scene]") {
    Bodies b;
    b.add(1.0, {0, 0, 0}, {}, 0.0, BodyKind::BlackHole);  // id 0
    b.add(1.0, {0, 1, 0}, {}, 0.0);                       // id 1: lightest
    b.add(100.0, {0, -1, 0}, {}, 0.0);                    // id 2: heaviest
    b.add(10.0, {0, 0, 1}, {}, 0.0);                      // id 3: in between
    SceneOptions opt;
    opt.min_pixels = 3.0;
    Scene s;
    build_scene(b, front_camera(), opt, s);
    REQUIRE(s.size() == 4);
    for (std::size_t k = 0; k < s.size(); ++k) {
        CHECK(s.radius_px[k] >= 3.0);
        if (s.id[k] == 0) {
            CHECK(s.kind[k] == static_cast<std::uint8_t>(BodyKind::BlackHole));
            CHECK(s.color[k] == pack_rgba(0, 0, 0));
        }
    }
    auto color_of = [&](std::uint32_t id) {
        for (std::size_t k = 0; k < s.size(); ++k) if (s.id[k] == id) return s.color[k];
        return std::uint32_t{0};
    };
    // The lightest body of the frame (mass 1) takes the first stop; the heaviest the last.
    CHECK(color_of(1) == pack_rgba(255, 120, 80));
    CHECK(color_of(2) == pack_rgba(155, 190, 255));
    CHECK(mass_color(0.5) == pack_rgba(255, 244, 214));
    CHECK(color_of(3) == mass_color(0.5));  // 10 is the geometric mean of 1 and 100
}

TEST_CASE("Rebuilding a scene is deterministic and reuses the storage", "[view][scene]") {
    Bodies b;
    for (int i = 0; i < 50; ++i) b.add(1.0, {std::sin(i * 1.0), std::cos(i * 1.0), 0.1 * i}, {});
    Scene a, c;
    build_scene(b, Camera{}, SceneOptions{}, a);
    build_scene(b, Camera{}, SceneOptions{}, c);
    build_scene(b, Camera{}, SceneOptions{}, c);  // second time into the same object
    CHECK(a.id == c.id);
    CHECK(a.x == c.x);
    CHECK(a.color == c.color);
}

TEST_CASE("A4: auto-framing a Plummer sphere shows 95% of it without wasting the image",
          "[view][camera][A4]") {
    const Scenario s = load_scenario(scenario_file("plummer-10k"));
    const double aspect = 16.0 / 9.0;
    const Camera cam = auto_frame(s.bodies, aspect);
    SceneOptions opt;
    opt.width = 1600;
    opt.height = 900;
    opt.min_pixels = 0.0;
    Scene scene;
    build_scene(s.bodies, cam, opt, scene);
    CHECK(static_cast<double>(scene.size()) >= 0.95 * static_cast<double>(s.bodies.size()));

    // Bounding box of the bodies inside the 95th percentile of the distance: the image
    // must not be more than 5 times larger than it.
    const Vec3 com = cam.target;
    std::vector<std::pair<double, std::size_t>> by_distance;
    for (std::size_t i = 0; i < s.bodies.size(); ++i) {
        by_distance.emplace_back(norm(s.bodies.position(i) - com), i);
    }
    std::sort(by_distance.begin(), by_distance.end());
    const std::size_t keep = static_cast<std::size_t>(std::ceil(0.95 * by_distance.size()));
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (std::size_t k = 0; k < keep; ++k) {
        const Projected p = project(cam, s.bodies.position(by_distance[k].second), opt.width, opt.height);
        x0 = std::min(x0, p.x); x1 = std::max(x1, p.x);
        y0 = std::min(y0, p.y); y1 = std::max(y1, p.y);
    }
    const double needed = (x1 - x0) * (y1 - y0);
    CHECK(opt.width * opt.height <= 5.0 * needed);
}

TEST_CASE("A5: picking uses the nearest centre, ties go to the smaller id", "[view][scene][A5]") {
    Bodies b;
    b.add(1.0, {0, 0.0, 0}, {}, 0.5);   // id 0 at the centre
    b.add(1.0, {0, 0.0, 0}, {}, 0.5);   // id 1 exactly on top of it
    b.add(1.0, {0, 3.0, 0}, {}, 0.5);   // id 2, to the right
    Scene s;
    SceneOptions opt;
    opt.width = 800;
    opt.height = 600;
    build_scene(b, front_camera(), opt, s);
    REQUIRE(s.size() == 3);
    const auto at_centre = pick(s, 400.0, 300.0);
    REQUIRE(at_centre.has_value());
    CHECK(*at_centre == 0);
    // The centre pixel of a picked sprite is where it is drawn.
    for (std::size_t k = 0; k < s.size(); ++k) {
        const auto hit = pick(s, s.x[k], s.y[k]);
        REQUIRE(hit.has_value());
        CHECK(*hit == (s.id[k] == 1 ? 0u : s.id[k]));
    }
    CHECK_FALSE(pick(s, 5.0, 5.0).has_value());
    // Between two sprites the nearer centre wins.
    const double mid = 0.5 * (s.x[0] + s.x[1]);
    CHECK(pick(s, mid, 300.0).has_value());
}

TEST_CASE("A15: playback transitions", "[view][playback][A15]") {
    Playback p(10, 10.0);  // 10 frames, 10 fps at speed 1
    CHECK(p.playing());
    CHECK(p.frame_index() == 0);

    p.advance(0.35);
    CHECK(p.frame_index() == 3);
    p.pause();
    p.advance(5.0);  // paused: nothing moves
    CHECK(p.frame_index() == 3);
    p.step();
    CHECK(p.frame_index() == 4);
    CHECK_FALSE(p.playing());

    p.play();
    p.set_speed(2.0);
    p.advance(0.1);  // 2 frames
    CHECK(p.frame_index() == 6);

    // Speed limits.
    p.set_speed(1000.0);
    CHECK(p.speed() == Playback::kMaxSpeed);
    p.set_speed(0.0);
    CHECK(p.speed() == Playback::kMinSpeed);
    p.set_speed(1.0);
    p.faster();
    CHECK(p.speed() == 2.0);
    p.slower();
    p.slower();
    CHECK(p.speed() == 0.5);

    // The end: it stops on the last frame and play does nothing until restart.
    p.set_speed(16.0);
    p.advance(10.0);
    CHECK(p.frame_index() == 9);
    CHECK(p.ended());
    CHECK_FALSE(p.playing());
    p.play();
    CHECK_FALSE(p.playing());
    p.step();
    CHECK(p.frame_index() == 9);
    p.restart();
    CHECK(p.frame_index() == 0);
    CHECK(p.playing());
    CHECK_FALSE(p.ended());

    // Seeking: clamped, keeps the paused state, seeking to the end while playing ends it.
    p.pause();
    CHECK(p.seek(7));
    CHECK(p.frame_index() == 7);
    CHECK_FALSE(p.playing());
    CHECK(p.seek(1000));
    CHECK(p.frame_index() == 9);
    CHECK_FALSE(p.ended());
    p.play();
    CHECK(p.seek(2));
    CHECK(p.playing());
    CHECK(p.seek(9));
    CHECK(p.ended());
    CHECK(p.seek(3));  // seeking back clears the end
    CHECK_FALSE(p.ended());

    CHECK_THROWS_AS(Playback(10, 0.0), ValidationError);
}

TEST_CASE("A live playback never ends and cannot seek", "[view][playback][A15]") {
    Playback live(0);
    CHECK_FALSE(live.seekable());
    CHECK_FALSE(live.seek(5));
    live.advance(100.0);
    CHECK_FALSE(live.ended());
    CHECK(live.playing());
    live.pause();
    CHECK_FALSE(live.playing());
}
