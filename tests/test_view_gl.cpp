// Spec 004 A11: the OpenGL renderer against the software renderer, pixel by pixel. Runs
// wherever an OpenGL 3.3 context can be created (CI: Mesa llvmpipe under xvfb) and is
// skipped otherwise.

#include <glad/glad.h>
// glad must come before GLFW.
#include <GLFW/glfw3.h>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <random>
#include <vector>

#include "io/scenario.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"
#include "view/gl/gl_renderer.hpp"
#include "view/session.hpp"
#include "view/soft_renderer.hpp"
#include "view/trails.hpp"

using namespace eh;
using namespace eh::view;

namespace {

/// A hidden window with a current 3.3 core context, or `ok == false`.
struct Context {
    GLFWwindow* window = nullptr;
    bool initialised = false;
    bool ok = false;

    Context() {
        initialised = glfwInit() == GLFW_TRUE;
        if (!initialised) return;
        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
        glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
        window = glfwCreateWindow(64, 64, "eh test", nullptr, nullptr);
        if (!window) return;
        glfwMakeContextCurrent(window);
        ok = gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress)) != 0;
    }
    ~Context() {
        if (window) glfwDestroyWindow(window);
        if (initialised) glfwTerminate();
    }
    Context(const Context&) = delete;
    Context& operator=(const Context&) = delete;
};

/// One context for the whole process: GLFW does not reliably come back after
/// glfwTerminate, and a failed re-creation would look like a machine without OpenGL.
bool gl_available() {
    static Context context;
    return context.ok;
}

}  // namespace

TEST_CASE("A11: the OpenGL renderer matches the software renderer on figure-eight", "[view][gl][A11]") {
    if (!gl_available()) SKIP("no OpenGL 3.3 context available");

    constexpr int kWidth = 320, kHeight = 180;
    eh::testing::TempDir dir;
    Scenario scenario = load_scenario(std::filesystem::path(EH_SCENARIOS_DIR) / "figure-eight.toml");
    scenario.steps = 590;
    scenario.output_interval = 10;
    RunOptions run;
    run.output_dir = dir.path();
    run.write_csv = false;
    run_simulation(std::move(scenario), run);

    // An off-screen RGBA8 target: the pixels of a hidden window are not defined.
    GLuint fbo = 0, color = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, kWidth, kHeight);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);
    REQUIRE(glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE);

    Session session(dir.file("snapshots.ehs"), kWidth, kHeight);
    REQUIRE(session.hud().frame_count == 60);
    int worst = 0;
    std::size_t lit = 0;
    {
        gl::GlRenderer renderer;  // destroyed while the context is still alive
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(kWidth) * kHeight * 4);
        for (std::size_t frame = 0; frame < 60; ++frame) {
            session.seek(frame);
            renderer.render(session.scene());
            glReadPixels(0, 0, kWidth, kHeight, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            const Image reference = session.render_image();
            for (int y = 0; y < kHeight; ++y) {
                const std::uint8_t* row = pixels.data() + static_cast<std::size_t>(kHeight - 1 - y) * kWidth * 4;
                for (int x = 0; x < kWidth; ++x) {
                    for (int c = 0; c < 3; ++c) {
                        worst = std::max(worst, std::abs(int{row[4 * x + c]} - int{reference.pixel(x, y)[c]}));
                    }
                    if (reference.pixel(x, y)[0] > 100) ++lit;
                }
            }
        }
        CHECK(glGetError() == GL_NO_ERROR);
    }
    glDeleteRenderbuffers(1, &color);
    glDeleteFramebuffers(1, &fbo);

    WARN("A11 measured: worst per-channel difference " << worst << " over 60 frames, glow included, on "
         << reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    CHECK(lit > 100);  // the comparison is not between two empty images
    CHECK(worst <= 2);
}

namespace {

/// Draws `scene` with both renderers and compares them.
struct Difference {
    int worst = 0;                 // largest per-channel difference
    std::size_t over_two = 0;      // pixels with a channel more than 2 levels off
    std::size_t lit = 0;           // pixels clearly brighter than the background
};

Difference compare(const Scene& scene) {
    const int w = scene.width, h = scene.height;
    GLuint fbo = 0, color = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glGenRenderbuffers(1, &color);
    glBindRenderbuffer(GL_RENDERBUFFER, color);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, color);

    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(w) * h * 4);
    {
        gl::GlRenderer renderer;
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        renderer.render(scene);
        glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
        CHECK(glGetError() == GL_NO_ERROR);
    }
    glDeleteRenderbuffers(1, &color);
    glDeleteFramebuffers(1, &fbo);

    SoftRenderer soft;
    Image reference;
    soft.render(scene, reference, 1);
    Difference out;
    for (int y = 0; y < h; ++y) {
        const std::uint8_t* row = pixels.data() + static_cast<std::size_t>(h - 1 - y) * w * 4;
        for (int x = 0; x < w; ++x) {
            int pixel = 0;
            for (int c = 0; c < 3; ++c) pixel = std::max(pixel, std::abs(int{row[4 * x + c]} - int{reference.pixel(x, y)[c]}));
            out.worst = std::max(out.worst, pixel);
            if (pixel > 2) ++out.over_two;
            if (reference.pixel(x, y)[0] > 40) ++out.lit;
        }
    }
    return out;
}

SceneOptions small_options() {
    SceneOptions o;
    o.width = 320;
    o.height = 180;
    return o;
}

}  // namespace

TEST_CASE("A11: black hole, lensing and trails match the software renderer", "[view][gl][A11]") {
    if (!gl_available()) SKIP("no OpenGL 3.3 context available");

    TrailStore trails(12);
    Bodies bodies;
    for (int frame = 0; frame < 12; ++frame) {
        bodies = Bodies{};
        bodies.add(50.0, {0, 0, 0}, {}, 0.7, BodyKind::BlackHole);
        for (int k = 0; k < 6; ++k) {
            const double a = 0.2 * frame + k * 1.0471975511965976;
            const double r = 2.0 + 0.5 * (k % 3);
            bodies.add(1.0 + k, {r * std::cos(a), r * std::sin(a), 0.2 * k}, {}, 0.0);
        }
        trails.update(bodies);
    }
    Camera camera;
    camera.yaw = 0.5;
    camera.pitch = 0.5;
    camera.distance = 12.0;
    Scene scene;
    build_scene(bodies, camera, small_options(), scene);
    build_trails(trails, camera, small_options(), scene);
    REQUIRE_FALSE(scene.lenses.empty());
    REQUIRE_FALSE(scene.seg_alpha.empty());

    const Difference d = compare(scene);
    WARN("A11 black hole and trails: worst " << d.worst << ", pixels over 2 levels: " << d.over_two);
    CHECK(d.lit > 200);
    CHECK(d.worst <= 2);
}

TEST_CASE("A11: hundreds of crossing trails match the software renderer", "[view][gl][A11]") {
    if (!gl_available()) SKIP("no OpenGL 3.3 context available");

    std::mt19937_64 rng(11);
    std::uniform_real_distribution<double> u(-5.0, 5.0);
    std::vector<Vec3> p(300), v(300);
    for (std::size_t i = 0; i < p.size(); ++i) {
        p[i] = {u(rng), u(rng), u(rng)};
        v[i] = {0.05 * u(rng), 0.05 * u(rng), 0.05 * u(rng)};
    }
    TrailStore trails(40);
    Bodies bodies;
    for (int frame = 0; frame < 40; ++frame) {
        bodies = Bodies{};
        for (std::size_t i = 0; i < p.size(); ++i) {
            p[i] += v[i];
            bodies.add(1.0 + static_cast<double>(i % 9), p[i], {}, 0.03);
        }
        trails.update(bodies);
    }
    Camera camera;
    camera.distance = 18.0;
    Scene scene;
    build_scene(bodies, camera, small_options(), scene);
    build_trails(trails, camera, small_options(), scene);

    const Difference d = compare(scene);
    WARN("A11 crossing trails: worst " << d.worst << ", pixels over 2 levels: " << d.over_two << " of 57600, "
         << scene.seg_alpha.size() << " segments");
    CHECK(d.lit > 1000);
    CHECK(d.worst <= 2);
}

TEST_CASE("A11: level of detail matches the software renderer", "[view][gl][R9]") {
    if (!gl_available()) SKIP("no OpenGL 3.3 context available");

    std::mt19937_64 rng(12);
    std::normal_distribution<double> g(0.0, 2.0);
    Bodies bodies;
    bodies.add(100.0, {0, 0, 0}, {}, 0.6, BodyKind::BlackHole);
    for (int i = 0; i < 25000; ++i) bodies.add(1.0 + i % 9, {g(rng), g(rng), g(rng)}, {});
    Camera camera;
    camera.distance = 14.0;
    Scene scene;
    build_scene(bodies, camera, small_options(), scene);
    REQUIRE(scene.points);

    const Difference d = compare(scene);
    WARN("A11 level of detail: worst " << d.worst << ", pixels over 2 levels: " << d.over_two);
    CHECK(d.lit > 1000);
    CHECK(d.worst <= 2);
}
