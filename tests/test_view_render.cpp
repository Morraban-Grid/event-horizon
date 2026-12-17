// Spec 004, milestone 2: trails, the software renderer, PNG and screenshots (R7, R8, R15 to R17,
// A7 to A10, A13).

#include <numbers>
#include <algorithm>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include <stb_image.h>

#include "core/bodies.hpp"
#include "core/error.hpp"
#include "io/binary_snapshot.hpp"
#include "io/scenario.hpp"
#include "temp_dir.hpp"
#include "view/camera.hpp"
#include "view/png.hpp"
#include "view/scene.hpp"
#include "view/screenshot.hpp"
#include "view/soft_renderer.hpp"
#include "view/trails.hpp"

using namespace eh;
using namespace eh::view;

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
#define EH_SLOW_BUILD 1
#elif defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(thread_sanitizer)
#define EH_SLOW_BUILD 1
#endif
#endif

namespace {

std::filesystem::path data(const char* name) { return std::filesystem::path(EH_TEST_DATA_DIR) / name; }
std::filesystem::path scenario_file(const std::string& name) {
    return std::filesystem::path(EH_SCENARIOS_DIR) / (name + ".toml");
}

Camera front(double distance) {
    Camera c;
    c.yaw = 0.0;
    c.pitch = 0.0;
    c.distance = distance;
    return c;
}

/// A black hole, a ring of stars and moving trails: exercises every drawing path.
struct DemoScene {
    Bodies bodies;
    TrailStore trails{12};
    Camera camera;
    SceneOptions options;
    Scene scene;

    explicit DemoScene(int w = 320, int h = 180) {
        options.width = w;
        options.height = h;
        camera.yaw = 0.5;
        camera.pitch = 0.5;
        camera.distance = 12.0;
        for (int frame = 0; frame < 12; ++frame) {
            Bodies b;
            b.add(50.0, {0, 0, 0}, {}, 0.7, BodyKind::BlackHole);
            for (int k = 0; k < 6; ++k) {
                const double a = 0.2 * frame + k * 1.0471975511965976;
                const double r = 2.0 + 0.5 * (k % 3);
                b.add(1.0 + k, {r * std::cos(a), r * std::sin(a), 0.2 * k}, {}, 0.0);
            }
            trails.update(b);
            bodies = std::move(b);
        }
        build_scene(bodies, camera, options, scene);
        build_trails(trails, camera, options, scene);
    }
};

double luminance(const Image& img, int x, int y) {
    const std::uint8_t* p = img.pixel(x, y);
    return 0.2126 * p[0] + 0.7152 * p[1] + 0.0722 * p[2];
}

void write_snapshot(const std::filesystem::path& path, const Bodies& bodies) {
    BinarySnapshotWriter w(path);
    SnapshotFrame f;
    f.bodies = bodies;
    w.write(f);
    w.flush();
}

/// Compares with a committed reference PNG. With EH_UPDATE_REFERENCE set, writes it instead.
void check_against_reference(const Image& image, const char* name) {
    const std::filesystem::path path = data(name);
    if (std::getenv("EH_UPDATE_REFERENCE")) write_png(path, image);
    int w = 0, h = 0, n = 0;
    unsigned char* ref = stbi_load(path.string().c_str(), &w, &h, &n, 4);
    REQUIRE(ref != nullptr);
    REQUIRE(w == image.width);
    REQUIRE(h == image.height);
    std::size_t different = 0;
    int worst = 0;
    for (std::size_t i = 0; i < image.rgba.size(); ++i) {
        const int d = std::abs(static_cast<int>(image.rgba[i]) - static_cast<int>(ref[i]));
        worst = std::max(worst, d);
        if (d != 0) ++different;
    }
    stbi_image_free(ref);
    INFO(name << ": " << different << " bytes differ, worst " << worst);
    // Byte exact on the machine that made the reference; one level of slack elsewhere,
    // where libm may round a sine or cosine of the camera differently (spec 004 A7).
    CHECK(worst <= 1);
    CHECK(different * 1000 <= image.rgba.size());
}

}  // namespace

TEST_CASE("Trails keep the last N points per body and follow ids", "[view][trails]") {
    TrailStore store(4);
    CHECK(store.tracked() == 0);
    for (int k = 0; k < 6; ++k) {
        Bodies b;
        b.add(1.0, {static_cast<double>(k), 0, 0}, {});   // id 0
        b.add(1.0, {0, static_cast<double>(k), 0}, {});   // id 1
        store.update(b);
    }
    CHECK(store.tracked() == 2);
    REQUIRE(store.points(0) == 4);
    CHECK(store.point(0, 0).x == 2.0f);  // oldest kept
    CHECK(store.point(0, 3).x == 5.0f);  // newest
    CHECK(store.point(1, 3).y == 5.0f);
    CHECK(store.points(99) == 0);

    // A merge removes id 0: its trail disappears, the other keeps its own history, and the
    // slot is reused by a new body without leaking the old points.
    Bodies after;
    after.add_with_id(1, 1.0, {0, 6, 0}, {});
    after.add_with_id(7, 1.0, {9, 9, 9}, {});
    store.update(after);
    CHECK(store.points(0) == 0);
    CHECK(store.points(1) == 4);
    CHECK(store.point(1, 3).y == 6.0f);
    CHECK(store.point(1, 0).y == 3.0f);
    REQUIRE(store.points(7) == 1);
    CHECK(store.point(7, 0).x == 9.0f);
    CHECK(store.tracked() == 2);

    TrailStore off(0);
    off.update(after);
    CHECK(off.tracked() == 0);
}

TEST_CASE("Trail segments grow in alpha from the tail to the head", "[view][trails][A8]") {
    TrailStore store(10);
    for (int k = 0; k < 10; ++k) {
        Bodies b;
        b.add(1.0, {0, 0.5 * k, 0}, {});  // image right is +y for this camera
        store.update(b);
    }
    Scene scene;
    SceneOptions opt;
    Camera cam = front(20.0);
    cam.target = {0, 2.25, 0};
    build_trails(store, cam, opt, scene);
    REQUIRE(scene.seg_alpha.size() == 9);
    for (std::size_t k = 1; k < scene.seg_alpha.size(); ++k) CHECK(scene.seg_alpha[k] > scene.seg_alpha[k - 1]);
    CHECK(scene.seg_alpha.back() == Catch::Approx(kTrailMaxAlpha));
    // Consecutive segments share their end points.
    for (std::size_t k = 1; k < scene.seg_alpha.size(); ++k) {
        CHECK(scene.seg_x0[k] == scene.seg_x1[k - 1]);
        CHECK(scene.seg_y0[k] == scene.seg_y1[k - 1]);
    }

    // Rendered, the line is brighter towards the head (skip the sprite at the end).
    Bodies last;
    last.add(1.0, {99, 99, 99}, {});  // far away: the sprite is not drawn on the line
    Scene only_trails;
    only_trails.width = opt.width;
    only_trails.height = opt.height;
    build_trails(store, cam, opt, only_trails);
    SoftRenderer r;
    Image img;
    r.render(only_trails, img, 1);
    double previous = -1.0;
    for (std::size_t k = 0; k < only_trails.seg_alpha.size(); ++k) {
        const int x = static_cast<int>(0.5 * (only_trails.seg_x0[k] + only_trails.seg_x1[k]));
        const int y = static_cast<int>(only_trails.seg_y0[k]);
        const double l = luminance(img, x, y);
        CHECK(l > previous);
        previous = l;
    }
}

TEST_CASE("A8: a sprite is centred, has the right size and a dark black hole", "[view][render][A8]") {
    SoftRenderer renderer;
    Image img;
    SceneOptions opt;
    opt.width = 400;
    opt.height = 300;
    const Camera cam = front(20.0);

    SECTION("an ordinary body") {
        Bodies b;
        b.add(1.0, {0, 0.7, -0.4}, {}, 1.2);
        Scene scene;
        build_scene(b, cam, opt, scene);
        build_trails(TrailStore(0), cam, opt, scene);
        REQUIRE(scene.size() == 1);
        renderer.render(scene, img, 2);

        double sx = 0, sy = 0, area = 0;
        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) {
                if (img.pixel(x, y)[2] >= 147) {  // brighter than half way between the glow and the sprite
                    sx += x + 0.5;
                    sy += y + 0.5;
                    area += 1.0;
                }
            }
        }
        REQUIRE(area > 0);
        CHECK(std::abs(sx / area - scene.x[0]) < 0.5);
        CHECK(std::abs(sy / area - scene.y[0]) < 0.5);
        const double expected = std::numbers::pi * scene.radius_px[0] * scene.radius_px[0];
        CHECK(std::abs(area - expected) <= 0.05 * expected);
    }

    SECTION("a black hole") {
        Bodies b;
        b.add(100.0, {0, 0, 0}, {}, 1.5, BodyKind::BlackHole);
        Scene scene;
        build_scene(b, cam, opt, scene);
        REQUIRE(scene.size() == 1);
        renderer.render(scene, img, 1);
        const double cx = scene.x[0], cy = scene.y[0], r = scene.radius_px[0];
        const double ring_w = std::max(1.5, 0.3 * r);
        double brightest = 0.0;
        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) {
                const double d = std::hypot(x + 0.5 - cx, y + 0.5 - cy);
                if (d <= r - 1.0) {
                    CHECK(img.pixel(x, y)[0] == 0);
                    CHECK(img.pixel(x, y)[1] == 0);
                    CHECK(img.pixel(x, y)[2] == 0);
                }
                if (d > r && d < r + ring_w) brightest = std::max(brightest, luminance(img, x, y));
            }
        }
        CHECK(brightest > 200.0);  // the rim is bright
        CHECK(luminance(img, 2, 2) < 20.0);  // and the far background is dark
    }
}

TEST_CASE("The black hole bends nearby light outwards, behind it only", "[view][scene][R8]") {
    Bodies b;
    b.add(100.0, {0, 0, 0}, {}, 1.0, BodyKind::BlackHole);  // id 0
    b.add(1.0, {-5.0, 1.5, 0}, {}, 0.0);                    // id 1: behind the hole (farther from the camera)
    b.add(1.0, {5.0, 1.5, 0}, {}, 0.0);                     // id 2: in front of it
    SceneOptions on;
    SceneOptions off;
    off.lensing = false;
    Camera cam = front(20.0);
    Scene a, c;
    build_scene(b, cam, on, a);
    build_scene(b, cam, off, c);
    REQUIRE(a.size() == 3);
    auto at = [](const Scene& s, std::uint32_t id) {
        for (std::size_t k = 0; k < s.size(); ++k) if (s.id[k] == id) return k;
        return std::size_t{0};
    };
    const std::size_t hole = at(c, 0);
    const std::size_t behind = at(c, 1);
    const std::size_t ahead = at(c, 2);
    // Farther from the hole after lensing, never in front.
    const auto dist = [&](const Scene& s, std::size_t k) {
        return std::hypot(s.x[k] - s.x[at(s, 0)], s.y[k] - s.y[at(s, 0)]);
    };
    CHECK(dist(a, at(a, 1)) > dist(c, behind));
    CHECK(dist(a, at(a, 1)) - dist(c, behind) <= c.radius_px[hole] + 1e-9);
    CHECK(a.x[at(a, 2)] == c.x[ahead]);
    CHECK(a.y[at(a, 2)] == c.y[ahead]);
}

TEST_CASE("A lensed star stays attached to the head of its trail", "[view][trails][R8]") {
    TrailStore store(6);
    Bodies b;
    for (int k = 0; k < 6; ++k) {
        b = Bodies{};
        b.add(100.0, {0, 0, 0}, {}, 1.0, BodyKind::BlackHole);
        b.add(1.0, {-5.0, 1.0 + 0.25 * k, 0}, {}, 0.0);  // moving behind the hole
        store.update(b);
    }
    const Camera cam = front(20.0);
    SceneOptions opt;
    Scene scene, plain;
    build_scene(b, cam, opt, scene);
    build_trails(store, cam, opt, scene);
    opt.lensing = false;
    build_scene(b, cam, opt, plain);
    std::size_t star = scene.id[0] == 1 ? 0 : 1;
    std::size_t plain_star = plain.id[0] == 1 ? 0 : 1;
    REQUIRE(std::hypot(scene.x[star] - plain.x[plain_star], scene.y[star] - plain.y[plain_star]) > 1.0);

    // The newest segment of the star's trail (the hole's own trail has zero length) ends on the star.
    double nearest = 1e300;
    for (std::size_t k = 0; k < scene.seg_alpha.size(); ++k) {
        if (scene.seg_alpha[k] != Catch::Approx(kTrailMaxAlpha)) continue;
        nearest = std::min(nearest, std::hypot(scene.seg_x1[k] - scene.x[star], scene.seg_y1[k] - scene.y[star]));
    }
    CHECK(nearest < 0.01);
}

TEST_CASE("A7: the software renderer is deterministic across threads and runs", "[view][render][A7]") {
    DemoScene demo(400, 225);
    SoftRenderer renderer;
    Image reference;
    renderer.render(demo.scene, reference, 1);
    for (const int threads : {1, 2, 3, 4, 8}) {
        for (int run = 0; run < 2; ++run) {
            Image img;
            renderer.render(demo.scene, img, threads);
            INFO("threads = " << threads);
            CHECK(img.rgba == reference.rgba);
        }
    }
    // The scene is not blank.
    const auto bg = std::count(reference.rgba.begin(), reference.rgba.end(), reference.rgba[0]);
    CHECK(static_cast<std::size_t>(bg) < reference.rgba.size());
}

TEST_CASE("A7: reference images", "[view][render][A7]") {
    SECTION("two-body-circular, frame 0") {
        const Scenario s = load_scenario(scenario_file("two-body-circular"));
        eh::testing::TempDir dir;
        write_snapshot(dir.file("s.ehs"), s.bodies);
        ScreenshotOptions o;
        o.input = dir.file("s.ehs");
        o.width = 320;
        o.height = 180;
        check_against_reference(render_screenshot(o), "reference_two_body_320x180.png");
    }
    SECTION("black hole with stars and trails") {
        DemoScene demo(320, 180);
        SoftRenderer renderer;
        Image img;
        renderer.render(demo.scene, img, 2);
        check_against_reference(img, "reference_black_hole_320x180.png");
    }
}

TEST_CASE("A9: PNG round trip", "[view][png][A9]") {
    DemoScene demo(96, 54);
    SoftRenderer renderer;
    Image img;
    renderer.render(demo.scene, img, 1);
    const std::vector<std::uint8_t> bytes = encode_png(img);
    REQUIRE(bytes.size() > 8);
    const std::uint8_t magic[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    CHECK(std::equal(magic, magic + 8, bytes.begin()));
    int w = 0, h = 0, n = 0;
    unsigned char* pixels = stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &w, &h, &n, 4);
    REQUIRE(pixels != nullptr);
    CHECK(w == img.width);
    CHECK(h == img.height);
    CHECK(std::equal(img.rgba.begin(), img.rgba.end(), pixels));
    stbi_image_free(pixels);

    eh::testing::TempDir dir;
    write_png(dir.file("x.png"), img);
    CHECK(std::filesystem::file_size(dir.file("x.png")) == bytes.size());
    CHECK_THROWS_AS(write_png(dir.file("no/such/dir/x.png"), img), IoError);
    CHECK_THROWS_AS(encode_png(Image{}), ValidationError);
}

TEST_CASE("A10: screenshots of every shipped scenario are not blank", "[view][screenshot][A10]") {
    eh::testing::TempDir dir;
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::directory_iterator(EH_SCENARIOS_DIR)) {
        if (entry.path().extension() != ".toml") continue;
        INFO(entry.path());
        const Scenario s = load_scenario(entry.path());
        write_snapshot(dir.file("s.ehs"), s.bodies);
        ScreenshotOptions o;
        o.input = dir.file("s.ehs");
        o.width = 320;
        o.height = 180;
        const Image img = render_screenshot(o);
        CHECK(img.width == 320);
        CHECK(img.height == 180);
        std::size_t lit = 0;
        for (int y = 0; y < img.height; ++y) {
            for (int x = 0; x < img.width; ++x) if (luminance(img, x, y) > 60.0) ++lit;
        }
        CHECK(lit > 3);
        ++count;
    }
    CHECK(count >= 8);
}

TEST_CASE("Screenshot options: frames, times, trails and errors", "[view][screenshot][A10]") {
    eh::testing::TempDir dir;
    {
        BinarySnapshotWriter w(dir.file("s.ehs"));
        SnapshotFrame f;
        for (int k = 0; k < 5; ++k) {
            f.step = static_cast<std::uint64_t>(k);
            f.time = 0.25 * k;
            f.bodies = Bodies{};
            f.bodies.add(10.0, {0, 0, 0}, {});
            f.bodies.add(1.0, {std::cos(0.5 * k), std::sin(0.5 * k), 0}, {});
            w.write(f);
        }
        w.flush();
    }
    ScreenshotOptions o;
    o.input = dir.file("s.ehs");
    o.width = 160;
    o.height = 90;
    o.frame = 3;
    const Image by_frame = render_screenshot(o);
    o.frame.reset();
    o.time = 0.76;  // nearest to 0.75, which is frame 3
    CHECK(render_screenshot(o).rgba == by_frame.rgba);

    o.time.reset();
    o.frame = 3;
    o.trails = 3;
    const Image with_trails = render_screenshot(o);
    CHECK(with_trails.rgba != by_frame.rgba);

    o.trails = 0;
    o.frame = 5;
    CHECK_THROWS_AS(render_screenshot(o), ValidationError);
    o.frame = 1;
    o.time = 0.0;
    CHECK_THROWS_AS(render_screenshot(o), ValidationError);
    o.time.reset();
    o.width = 4;
    CHECK_THROWS_AS(render_screenshot(o), ValidationError);

    int w = 0, h = 0;
    parse_size("1920x1080", w, h);
    CHECK(w == 1920);
    CHECK(h == 1080);
    for (const char* bad : {"", "x", "10x", "1920", "axb", "10x10", "1920x1080x2", "99999x100", "-5x100"}) {
        INFO(bad);
        CHECK_THROWS_AS(parse_size(bad, w, h), ValidationError);
    }
}

TEST_CASE("Level of detail: above the threshold bodies are additive single pixels", "[view][render][R9]") {
    Bodies b;
    b.add(1.0, {0, 0.013, 0.011}, {}, 0.5);
    b.add(1.0, {0, 0.013, 0.011}, {}, 0.5);
    b.add(1.0, {0, 3.013, 0.011}, {}, 0.5);
    SceneOptions opt;
    opt.width = 400;
    opt.height = 300;
    opt.lod_threshold = 3;
    const Camera cam = front(20.0);
    Scene scene;
    build_scene(b, cam, opt, scene);
    CHECK_FALSE(scene.points);  // at the threshold: still discs

    opt.lod_threshold = 2;
    build_scene(b, cam, opt, scene);
    REQUIRE(scene.points);
    TrailStore trails(4);
    trails.update(b);
    b.set_position(2, {0, 4, 0});
    trails.update(b);
    build_trails(trails, cam, opt, scene);
    CHECK(scene.seg_alpha.empty());  // no trails in this mode

    SoftRenderer renderer;
    Image img;
    renderer.render(scene, img, 3);
    std::size_t lit = 0;
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) if (luminance(img, x, y) > 20.0) ++lit;
    }
    CHECK(lit == 2);  // two coincident bodies share a pixel, the third has its own

    // A black hole is still drawn in full.
    b.add(100.0, {0, -3, 0}, {}, 1.0, BodyKind::BlackHole);
    build_scene(b, cam, opt, scene);
    REQUIRE(scene.points);
    renderer.render(scene, img, 1);
    lit = 0;
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) if (luminance(img, x, y) > 20.0) ++lit;
    }
    CHECK(lit > 100);
}

#ifndef EH_SLOW_BUILD
TEST_CASE("A12: scene construction for 10,000 bodies takes under 2 ms", "[view][scene][A12][perf]") {
    const Scenario s = load_scenario(scenario_file("plummer-10k"));
    SceneOptions opt;
    const Camera cam = auto_frame(s.bodies, 16.0 / 9.0);
    Scene scene;
    build_scene(s.bodies, cam, opt, scene);  // warm-up sizes the buffers
    const int reps = 300;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < reps; ++i) build_scene(s.bodies, cam, opt, scene);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / reps;
    WARN("A12 measured: " << ms << " ms per frame, " << scene.size() << " sprites");
    CHECK(ms < 2.0);
}

TEST_CASE("A13: a 1280x720 frame with 1,000 sprites and trails renders in under 100 ms", "[view][render][A13][perf]") {
    std::mt19937_64 rng(3);
    std::uniform_real_distribution<double> u(-8.0, 8.0);
    Bodies b;
    TrailStore trails(200);
    const int n = 1000;
    std::vector<Vec3> p(n), v(n);
    for (int i = 0; i < n; ++i) {
        p[i] = {u(rng), u(rng), u(rng)};
        v[i] = {0.02 * u(rng), 0.02 * u(rng), 0.0};
    }
    for (int frame = 0; frame < 200; ++frame) {
        Bodies f;
        for (int i = 0; i < n; ++i) {
            p[i] += v[i];
            f.add(1.0 + (i % 9), p[i], {}, 0.05);
        }
        trails.update(f);
        b = std::move(f);
    }
    Camera cam;
    cam.distance = 25.0;
    SceneOptions opt;
    Scene scene;
    SoftRenderer renderer;
    Image img;
    build_scene(b, cam, opt, scene);
    build_trails(trails, cam, opt, scene);
    renderer.render(scene, img, 4);  // warm-up
    const auto start = std::chrono::steady_clock::now();
    const int reps = 5;
    for (int i = 0; i < reps; ++i) renderer.render(scene, img, 4);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / reps;
    WARN("A13 measured: " << ms << " ms per frame, " << scene.size() << " sprites, " << scene.seg_alpha.size() << " segments");
    CHECK(ms < 100.0);
}
#endif
