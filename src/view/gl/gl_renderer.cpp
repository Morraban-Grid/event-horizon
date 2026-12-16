#include "gl_renderer.hpp"

#include <glad/glad.h>

#include <cstddef>
#include <string>

#include "core/error.hpp"

namespace eh::view::gl {

namespace {

// One quad per instance, large enough for `reach` pixels around the sprite centre.
// Positions are in pixels with y down, like the Scene.
const char* kVertexTemplate = R"(
layout(location = 0) in vec4 sprite;  // x, y, radius, is black hole
layout(location = 1) in vec4 color;
uniform vec2 viewport;
flat out vec4 v_sprite;
flat out vec3 v_color;
void main() {
    float r = sprite.z;
    float reach = REACH;
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vec2 p = sprite.xy + corner * (reach + 1.0);
    gl_Position = vec4(p.x / viewport.x * 2.0 - 1.0, 1.0 - p.y / viewport.y * 2.0, 0.0, 1.0);
    v_sprite = sprite;
    v_color = color.rgb;
}
)";

const char* kGlowFragment = R"(#version 330 core
uniform vec2 viewport;
flat in vec4 v_sprite;
flat in vec3 v_color;
out vec4 frag;
void main() {
    if (v_sprite.w > 0.5) discard;  // black holes have no ordinary glow
    vec2 p = vec2(gl_FragCoord.x, viewport.y - gl_FragCoord.y);
    float reach = min(3.0 * v_sprite.z, v_sprite.z + 16.0);
    float u = 1.0 - distance(p, v_sprite.xy) / reach;
    if (u <= 0.0) discard;
    frag = vec4(v_color * (0.30 * u * u), 0.0);
}
)";

const char* kDiscFragment = R"(#version 330 core
uniform vec2 viewport;
flat in vec4 v_sprite;
flat in vec3 v_color;
out vec4 frag;
void main() {
    vec2 p = vec2(gl_FragCoord.x, viewport.y - gl_FragCoord.y);
    float cov = clamp(v_sprite.z + 0.5 - distance(p, v_sprite.xy), 0.0, 1.0);
    if (cov <= 0.0) discard;
    frag = vec4(v_color, cov);
}
)";

GLuint compile(GLenum type, const std::string& source) {
    const GLuint shader = glCreateShader(type);
    const char* text = source.c_str();
    glShaderSource(shader, 1, &text, nullptr);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = {};
        glGetShaderInfoLog(shader, sizeof log, nullptr, log);
        glDeleteShader(shader);
        throw Error(std::string("shader compilation failed: ") + log);
    }
    return shader;
}

GLuint link(const std::string& reach, const char* fragment) {
    std::string vertex = kVertexTemplate;
    vertex.replace(vertex.find("REACH"), 5, reach);
    const GLuint vs = compile(GL_VERTEX_SHADER, "#version 330 core\n" + vertex);
    const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment);
    const GLuint program = glCreateProgram();
    glAttachShader(program, vs);
    glAttachShader(program, fs);
    glLinkProgram(program);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = GL_FALSE;
    glGetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok) {
        glDeleteProgram(program);
        throw Error("shader program failed to link");
    }
    return program;
}

}  // namespace

GlRenderer::GlRenderer() {
    glow_program_ = link("min(3.0 * r, r + 16.0)", kGlowFragment);
    disc_program_ = link("r", kDiscFragment);
    glow_viewport_ = glGetUniformLocation(glow_program_, "viewport");
    disc_viewport_ = glGetUniformLocation(disc_program_, "viewport");
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Instance), nullptr);
    glVertexAttribDivisor(0, 1);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Instance),
                          reinterpret_cast<const void*>(offsetof(Instance, color)));
    glVertexAttribDivisor(1, 1);
    glBindVertexArray(0);
}

GlRenderer::~GlRenderer() {
    glDeleteBuffers(1, &vbo_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(glow_program_);
    glDeleteProgram(disc_program_);
}

void GlRenderer::render(const Scene& scene) {
    glViewport(0, 0, scene.width, scene.height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);
    glClearColor(0.02f, 0.025f, 0.05f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    if (scene.size() == 0) return;

    instances_.clear();
    for (std::size_t k = 0; k < scene.size(); ++k) {
        const bool hole = scene.kind[k] == static_cast<std::uint8_t>(BodyKind::BlackHole);
        instances_.push_back({static_cast<float>(scene.x[k]), static_cast<float>(scene.y[k]),
                              static_cast<float>(scene.radius_px[k]), hole ? 1.0f : 0.0f, scene.color[k]});
    }
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(instances_.size() * sizeof(Instance)),
                 instances_.data(), GL_STREAM_DRAW);
    const auto count = static_cast<GLsizei>(instances_.size());
    const auto w = static_cast<float>(scene.width);
    const auto h = static_cast<float>(scene.height);

    glEnable(GL_BLEND);
    glUseProgram(glow_program_);
    glUniform2f(glow_viewport_, w, h);
    glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count);

    glUseProgram(disc_program_);
    glUniform2f(disc_viewport_, w, h);
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ZERO, GL_ONE);
    glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, count);

    glBindVertexArray(0);
    glUseProgram(0);
}

}  // namespace eh::view::gl
