#include "viewer_app.hpp"

#include <glad/glad.h>
// glad must come before GLFW.
#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "core/error.hpp"
#include "gl_renderer.hpp"
#include "view/png.hpp"
#include "view/session.hpp"

namespace eh::view::gl {

namespace {

constexpr const char* kNoWindow =
    "cannot open an OpenGL 3.3 window (is a display available?). "
    "`event-horizon-view screenshot` renders to a PNG without one";

struct Glfw {
    Glfw() {
        if (!glfwInit()) throw Error(kNoWindow);
    }
    ~Glfw() { glfwTerminate(); }
    Glfw(const Glfw&) = delete;
    Glfw& operator=(const Glfw&) = delete;
};

struct WindowDeleter {
    void operator()(GLFWwindow* w) const { glfwDestroyWindow(w); }
};
using Window = std::unique_ptr<GLFWwindow, WindowDeleter>;

struct Gui {
    explicit Gui(GLFWwindow* window) {
        ImGui::CreateContext();
        ImGui::GetIO().IniFilename = nullptr;  // do not leave imgui.ini in the user's directory
        ImGui::StyleColorsDark();
        ImGui_ImplGlfw_InitForOpenGL(window, true);  // chains to the callbacks installed before
        ImGui_ImplOpenGL3_Init("#version 330 core");
    }
    ~Gui() {
        ImGui_ImplOpenGL3_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }
    Gui(const Gui&) = delete;
    Gui& operator=(const Gui&) = delete;
};

int glfw_key(const char* name) {
    struct Named {
        const char* name;
        int code;
    };
    static constexpr Named kNamed[] = {{"Space", GLFW_KEY_SPACE}, {"Right", GLFW_KEY_RIGHT},
                                       {"Up", GLFW_KEY_UP},       {"Down", GLFW_KEY_DOWN},
                                       {"Home", GLFW_KEY_HOME},   {"Escape", GLFW_KEY_ESCAPE}};
    for (const Named& n : kNamed) {
        if (std::strcmp(n.name, name) == 0) return n.code;
    }
    return name[0];  // GLFW codes of letters and digits are their upper-case ASCII
}

/// Input state shared with the GLFW callbacks.
struct Input {
    Session* session = nullptr;
    double x = 0, y = 0;  // framebuffer pixels
    double press_x = 0, press_y = 0;
    bool left = false, right = false, dragged = false;
    double scale_x = 1, scale_y = 1;  // framebuffer pixels per window coordinate
    std::exception_ptr error;         // thrown in a callback, rethrown by the main loop
};

/// Exceptions must not unwind through GLFW, which is C.
template <class F>
void guarded(Input& in, F&& f) noexcept {
    try {
        f();
    } catch (...) {
        if (!in.error) in.error = std::current_exception();
    }
}

Input& input_of(GLFWwindow* w) { return *static_cast<Input*>(glfwGetWindowUserPointer(w)); }

void on_key(GLFWwindow* w, int key, int, int action, int) {
    if (action == GLFW_RELEASE || ImGui::GetIO().WantTextInput) return;
    for (const KeyBinding& b : key_bindings()) {
        if (glfw_key(b.key) != key) continue;
        const bool repeats = b.action == Action::Step;
        Input& in = input_of(w);
        if (action == GLFW_PRESS || repeats) guarded(in, [&] { in.session->apply(b.action); });
        return;
    }
}

void on_cursor(GLFWwindow* w, double wx, double wy) {
    Input& in = input_of(w);
    const double x = wx * in.scale_x, y = wy * in.scale_y;
    const double dx = x - in.x, dy = y - in.y;
    in.x = x;
    in.y = y;
    if (std::hypot(x - in.press_x, y - in.press_y) > 4.0 * in.scale_x) in.dragged = true;
    guarded(in, [&] {
        if (in.left) in.session->orbit_drag(dx, dy);
        if (in.right) in.session->pan_drag(dx, dy);
    });
}

void on_button(GLFWwindow* w, int button, int action, int) {
    Input& in = input_of(w);
    if (action == GLFW_PRESS) {
        if (ImGui::GetIO().WantCaptureMouse) return;  // the click belongs to the HUD
        in.press_x = in.x;
        in.press_y = in.y;
        in.dragged = false;
        in.left = button == GLFW_MOUSE_BUTTON_LEFT;
        in.right = button == GLFW_MOUSE_BUTTON_RIGHT;
    } else if (button == GLFW_MOUSE_BUTTON_LEFT) {
        if (in.left && !in.dragged) guarded(in, [&] { in.session->click(in.x, in.y); });
        in.left = false;
    } else if (button == GLFW_MOUSE_BUTTON_RIGHT) {
        in.right = false;
    }
}

void on_scroll(GLFWwindow* w, double, double dy) {
    Input& in = input_of(w);
    if (!ImGui::GetIO().WantCaptureMouse) guarded(in, [&] { in.session->scroll(dy); });
}

void draw_hud(Session& session, double fps, const std::string& message) {
    const HudModel h = session.hud();
    ImGui::SetNextWindowPos(ImVec2(10, 10), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("Event Horizon", nullptr,
                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse);
    if (h.live) ImGui::Text("live    %s", h.simulation.c_str());
    ImGui::Text("step    %llu", static_cast<unsigned long long>(h.step));
    ImGui::Text("time    %.6g", h.time);
    ImGui::Text("bodies  %zu", h.bodies);
    if (h.has_diagnostics) {
        ImGui::Text("merges  %llu", static_cast<unsigned long long>(h.merges));
        ImGui::Text("drift   %.3e", h.energy_drift);
    } else {
        ImGui::TextDisabled("no diagnostics.csv");
    }
    const ImVec4 red(1.0f, 0.35f, 0.3f, 1.0f);
    const ImVec4 normal = ImGui::GetStyleColorVec4(ImGuiCol_Text);
    if (h.d_over_rs && std::isfinite(*h.d_over_rs)) {
        ImGui::TextColored(h.d_over_rs_bad ? red : normal, "d / r_s %.3g", *h.d_over_rs);
    }
    if (h.v_over_c) ImGui::TextColored(h.v_over_c_bad ? red : normal, "v / c   %.3g", *h.v_over_c);
    ImGui::Text("fps     %.0f", fps);
    ImGui::Text("camera  %s", h.target.c_str());
    ImGui::Text("trails  %s", h.points ? "off (too many bodies)" : h.trails ? "on" : "off");
    if (h.black_hole) {
        ImGui::Text("lensing %s", h.lensing ? "on" : "off");
        ImGui::TextDisabled("black holes: artistic approximation,\nnot GR imaging");
    }
    ImGui::Separator();
    if (ImGui::Button(h.playing ? "Pause" : "Play", ImVec2(60, 0))) session.apply(Action::TogglePlay);
    ImGui::SameLine();
    if (ImGui::Button("Step")) session.apply(Action::Step);
    if (!h.live) {
        ImGui::SameLine();
        if (ImGui::Button("Restart")) session.apply(Action::Restart);
        int frame = static_cast<int>(h.frame);
        ImGui::SetNextItemWidth(190);
        if (ImGui::SliderInt("frame", &frame, 0, static_cast<int>(h.frame_count) - 1)) {
            session.seek(static_cast<std::size_t>(frame));
        }
        float speed = static_cast<float>(h.speed);
        ImGui::SetNextItemWidth(190);
        if (ImGui::SliderFloat("speed", &speed, static_cast<float>(Playback::kMinSpeed),
                               static_cast<float>(Playback::kMaxSpeed), "x%.2f", ImGuiSliderFlags_Logarithmic)) {
            session.set_speed(speed);
        }
    }
    if (h.selected) {
        ImGui::Separator();
        ImGui::Text("body %u%s", h.selected->id, h.selected->kind == BodyKind::BlackHole ? " (black hole)" : "");
        ImGui::Text("mass     %.6g", h.selected->mass);
        ImGui::Text("radius   %.6g", h.selected->radius);
        ImGui::Text("speed    %.6g", h.selected->speed);
        ImGui::Text("distance %.6g", h.selected->distance_to_target);
    }
    if (!h.warning.empty()) ImGui::TextColored(red, "%s", h.warning.c_str());
    if (!message.empty()) ImGui::TextUnformatted(message.c_str());
    ImGui::Separator();
    if (session.help_visible()) {
        ImGui::TextUnformatted(controls_help().c_str());
    } else {
        ImGui::TextDisabled("H for help");
    }
    ImGui::End();
}

Image read_framebuffer(int width, int height) {
    Image image;
    image.resize(width, height);
    std::vector<std::uint8_t> row(static_cast<std::size_t>(width) * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    for (int y = 0; y < height; ++y) {  // OpenGL rows run bottom-up
        glReadPixels(0, height - 1 - y, width, 1, GL_RGBA, GL_UNSIGNED_BYTE, row.data());
        std::memcpy(image.pixel(0, y), row.data(), row.size());
    }
    for (std::size_t i = 3; i < image.rgba.size(); i += 4) image.rgba[i] = 255;
    return image;
}

void run_window(Session& session, int width, int height, int max_frames,
                const std::filesystem::path& capture) {
    Glfw glfw;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);  // required on macOS
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    Window window(glfwCreateWindow(width, height, "Event Horizon", nullptr, nullptr));
    if (!window) throw Error(kNoWindow);
    glfwMakeContextCurrent(window.get());
    if (!gladLoadGLLoader(reinterpret_cast<GLADloadproc>(glfwGetProcAddress))) throw Error(kNoWindow);
    glfwSwapInterval(1);

    Input input;
    input.session = &session;
    glfwSetWindowUserPointer(window.get(), &input);
    glfwSetKeyCallback(window.get(), on_key);
    glfwSetCursorPosCallback(window.get(), on_cursor);
    glfwSetMouseButtonCallback(window.get(), on_button);
    glfwSetScrollCallback(window.get(), on_scroll);
    Gui gui(window.get());
    GlRenderer renderer;
    session.start();  // only now: without a window, a live run must not touch its output

    double previous = glfwGetTime();
    double fps = 0.0;
    int shown = 0;
    std::string message;
    while (!glfwWindowShouldClose(window.get()) && !session.quit_requested()) {
        glfwPollEvents();
        if (input.error) std::rethrow_exception(input.error);
        int fb_w = 0, fb_h = 0, win_w = 0, win_h = 0;
        glfwGetFramebufferSize(window.get(), &fb_w, &fb_h);
        glfwGetWindowSize(window.get(), &win_w, &win_h);
        if (fb_w <= 0 || fb_h <= 0 || win_w <= 0 || win_h <= 0) {  // minimised: sleep until something happens
            glfwWaitEventsTimeout(0.1);
            previous = glfwGetTime();
            continue;
        }
        input.scale_x = static_cast<double>(fb_w) / win_w;
        input.scale_y = static_cast<double>(fb_h) / win_h;
        float content_x = 1.0f, content_y = 1.0f;
        glfwGetWindowContentScale(window.get(), &content_x, &content_y);
        session.resize(fb_w, fb_h, content_x);

        const double now = glfwGetTime();
        const double dt = now - previous;
        previous = now;
        if (dt > 0.0) fps = fps == 0.0 ? 1.0 / dt : 0.95 * fps + 0.05 / dt;
        // A stall (window drag, slow frame) must not make playback jump ahead.
        session.update(std::min(dt, 0.1));

        if (session.take_screenshot_request()) {
            try {
                const auto path = unused_screenshot_path(".", session.frame().step);
                write_png(path, session.render_image());
                message = "saved " + path.filename().string();
            } catch (const Error& e) {
                message = e.what();
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        draw_hud(session, fps, message);
        ImGui::Render();

        renderer.render(session.scene());
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        ++shown;
        const bool last = max_frames > 0 && shown >= max_frames;
        if (last && !capture.empty()) write_png(capture, read_framebuffer(fb_w, fb_h));
        glfwSwapBuffers(window.get());
        if (last) break;
    }
}

}  // namespace

void run_replay(const ReplayOptions& options) {
    // Open the file first: a bad path should be reported as such, display or not.
    Session session(options.input, options.width, options.height);
    run_window(session, options.width, options.height, options.max_frames, options.capture);
}

void run_live(const LiveOptions& options) {
    Scenario scenario = load_scenario(options.scenario);
    if (options.threads >= 0) scenario.gravity.threads = options.threads;
    RunOptions run;
    run.output_dir = options.output_dir;
    Session session(std::make_unique<LiveSource>(std::move(scenario), std::move(run)),
                    options.pause_sim, options.width, options.height);
    run_window(session, options.width, options.height, options.max_frames, options.capture);
    session.finish();
}

}  // namespace eh::view::gl
