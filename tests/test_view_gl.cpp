// Spec 004 A11: the OpenGL renderer against the software renderer, pixel by pixel. Runs
// wherever an OpenGL 3.3 context can be created (CI: Mesa llvmpipe under xvfb) and is
// skipped otherwise.

#include <glad/glad.h>
// glad must come before GLFW.
#include <GLFW/glfw3.h>

#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "io/scenario.hpp"
#include "sim/simulation.hpp"
#include "temp_dir.hpp"
#include "view/gl/gl_renderer.hpp"
#include "view/session.hpp"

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

}  // namespace

TEST_CASE("A11: the OpenGL renderer matches the software renderer on figure-eight", "[view][gl][A11]") {
    Context context;
    if (!context.ok) SKIP("no OpenGL 3.3 context available");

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
