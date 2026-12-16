#include "gl_renderer.hpp"

#include <glad/glad.h>

#include <cmath>
#include <cstddef>
#include <string>

#include "core/error.hpp"

namespace eh::view::gl {

namespace {

// Positions are in pixels with y down, like the Scene.
const char* kSpriteVertex = R"(#version 330 core
layout(location = 0) in vec4 sprite;  // x, y, radius, is black hole
layout(location = 1) in vec4 color;
uniform vec2 viewport;
flat out vec4 v_sprite;
flat out vec3 v_color;
void main() {
    float r = sprite.z;
    float reach = sprite.w > 0.5 ? r + max(4.0, 2.0 * r) + max(1.5, 0.3 * r) : min(3.0 * r, r + 16.0);
    reach = max(reach, r) + 1.0;
    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)) * 2.0 - 1.0;
    vec2 p = sprite.xy + corner * reach;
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
    if (v_sprite.w > 0.5) discard;  // a black hole has its own halo
    vec2 p = vec2(gl_FragCoord.x, viewport.y - gl_FragCoord.y);
    float reach = min(3.0 * v_sprite.z, v_sprite.z + 16.0);
    float u = 1.0 - distance(p, v_sprite.xy) / reach;
    if (u <= 0.0) discard;
    frag = vec4(v_color * (0.30 * u * u), 0.0);
}
)";

// Premultiplied output, blended with (ONE, ONE_MINUS_SRC_ALPHA): alpha hides what is
// behind, rgb is added. That is a disc for a star, and dark disc + ring + halo for a hole.
const char* kDiscFragment = R"(#version 330 core
uniform vec2 viewport;
flat in vec4 v_sprite;
flat in vec3 v_color;
out vec4 frag;
void main() {
    vec2 p = vec2(gl_FragCoord.x, viewport.y - gl_FragCoord.y);
    float d = distance(p, v_sprite.xy);
    float r = v_sprite.z;
    float cov = clamp(r + 0.5 - d, 0.0, 1.0);
    if (v_sprite.w < 0.5) {
        if (cov <= 0.0) discard;
        frag = vec4(v_color * cov, cov);
        return;
    }
    float ring_w = max(1.5, 0.3 * r);
    float halo = r + max(4.0, 2.0 * r);
    vec3 add = vec3(0.0);
    if (d > r && d < halo) {
        float u = 1.0 - (d - r) / (halo - r);
        add += vec3(1.0, 0.75, 0.43) * (0.25 * u * u);
    }
    float t = abs(d - (r + 0.5 * ring_w)) * (2.0 / ring_w);
    if (t < 1.0) add += vec3(1.0, 0.92, 0.78) * (0.9 * (1.0 - t));
    frag = vec4(add, cov);
}
)";

const char* kPointVertex = R"(#version 330 core
layout(location = 0) in vec4 sprite;  // x, y already at a pixel centre
layout(location = 1) in vec4 color;
uniform vec2 viewport;
flat out vec3 v_color;
void main() {
    gl_Position = vec4(sprite.x / viewport.x * 2.0 - 1.0, 1.0 - sprite.y / viewport.y * 2.0, 0.0, 1.0);
    v_color = color.rgb;
}
)";

const char* kPointFragment = R"(#version 330 core
flat in vec3 v_color;
out vec4 frag;
void main() { frag = vec4(v_color, 0.0); }
)";

const char* kTrailVertex = R"(#version 330 core
layout(location = 0) in vec4 ends;  // x0, y0, x1, y1
layout(location = 1) in float alpha;
layout(location = 2) in vec4 color;
uniform vec2 viewport;
flat out vec4 v_ends;
flat out float v_alpha;
flat out vec3 v_color;
void main() {
    vec2 e = ends.zw - ends.xy;
    float len = length(e);
    vec2 along = len > 0.0 ? e / len : vec2(1.0, 0.0);
    vec2 across = vec2(-along.y, along.x);
    float end = float(gl_VertexID >> 1);
    float side = float(gl_VertexID & 1) * 2.0 - 1.0;
    vec2 p = mix(ends.xy, ends.zw, end) + 1.5 * ((end * 2.0 - 1.0) * along + side * across);
    gl_Position = vec4(p.x / viewport.x * 2.0 - 1.0, 1.0 - p.y / viewport.y * 2.0, 0.0, 1.0);
    v_ends = ends;
    v_alpha = alpha;
    v_color = color.rgb;
}
)";

const char* kTrailFragment = R"(#version 330 core
uniform vec2 viewport;
flat in vec4 v_ends;
flat in float v_alpha;
flat in vec3 v_color;
out vec4 frag;
void main() {
    vec2 p = vec2(gl_FragCoord.x, viewport.y - gl_FragCoord.y) - v_ends.xy;
    vec2 e = v_ends.zw - v_ends.xy;
    float len2 = dot(e, e);
    float t = len2 > 0.0 ? clamp(dot(p, e) / len2, 0.0, 1.0) : 0.0;
    float cov = 1.0 - length(p - t * e);
    if (cov <= 0.0) discard;
    float w = v_alpha * min(cov, 1.0);
    frag = vec4(v_color * w, w);
}
)";

const char* kResolveVertex = R"(#version 330 core
void main() {
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)";

const char* kResolveFragment = R"(#version 330 core
uniform sampler2D image;
out vec4 frag;
void main() {
    frag = vec4(clamp(texelFetch(image, ivec2(gl_FragCoord.xy), 0).rgb, 0.0, 1.0), 1.0);
}
)";

GLuint compile(GLenum type, const char* source) {
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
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

unsigned link(const char* vertex, const char* fragment) {
    const GLuint vs = compile(GL_VERTEX_SHADER, vertex);
    GLuint fs = 0;
    try {
        fs = compile(GL_FRAGMENT_SHADER, fragment);
    } catch (...) {
        glDeleteShader(vs);
        throw;
    }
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

const void* offset(std::size_t bytes) { return reinterpret_cast<const void*>(bytes); }

}  // namespace

GlRenderer::GlRenderer() {
    try {
        auto make = [](Program& p, const char* vertex, const char* fragment) {
            p.id = link(vertex, fragment);
            p.viewport = glGetUniformLocation(p.id, "viewport");
        };
        make(glow_, kSpriteVertex, kGlowFragment);
        make(disc_, kSpriteVertex, kDiscFragment);
        make(point_, kPointVertex, kPointFragment);
        make(trail_, kTrailVertex, kTrailFragment);
        make(resolve_, kResolveVertex, kResolveFragment);
    } catch (...) {
        destroy();
        throw;
    }

    glGenVertexArrays(1, &empty_vao_);
    glGenVertexArrays(1, &sprite_vao_);
    glGenBuffers(1, &sprite_vbo_);
    glBindVertexArray(sprite_vao_);
    glEnableVertexAttribArray(0);
    glVertexAttribDivisor(0, 1);
    glEnableVertexAttribArray(1);
    glVertexAttribDivisor(1, 1);

    glGenVertexArrays(1, &trail_vao_);
    glGenBuffers(1, &trail_vbo_);
    glBindVertexArray(trail_vao_);
    glBindBuffer(GL_ARRAY_BUFFER, trail_vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Segment), offset(0));
    glVertexAttribDivisor(0, 1);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, sizeof(Segment), offset(offsetof(Segment, alpha)));
    glVertexAttribDivisor(1, 1);
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Segment), offset(offsetof(Segment, color)));
    glVertexAttribDivisor(2, 1);
    glBindVertexArray(0);

    glGenFramebuffers(1, &fbo_);
    glGenTextures(1, &texture_);
}

GlRenderer::~GlRenderer() { destroy(); }

void GlRenderer::destroy() noexcept {
    // Deleting the name 0 is a no-op in OpenGL; programs that were never made are 0.
    for (const Program* p : {&glow_, &point_, &disc_, &trail_, &resolve_}) {
        if (p->id) glDeleteProgram(p->id);
    }
    if (sprite_vao_) glDeleteVertexArrays(1, &sprite_vao_);
    if (trail_vao_) glDeleteVertexArrays(1, &trail_vao_);
    if (empty_vao_) glDeleteVertexArrays(1, &empty_vao_);
    if (sprite_vbo_) glDeleteBuffers(1, &sprite_vbo_);
    if (trail_vbo_) glDeleteBuffers(1, &trail_vbo_);
    if (fbo_) glDeleteFramebuffers(1, &fbo_);
    if (texture_) glDeleteTextures(1, &texture_);
}

void GlRenderer::resize_target(int width, int height) {
    if (width == width_ && height == height_) return;
    glBindTexture(GL_TEXTURE_2D, texture_);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, width, height, 0, GL_RGBA, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture_, 0);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        throw Error("cannot create a floating-point framebuffer");
    }
    width_ = width;
    height_ = height;
}

void GlRenderer::draw_sprites(const Program& program, std::size_t first, std::size_t count) {
    if (count == 0) return;
    // OpenGL 3.3 has no base instance: the range is selected with the attribute offsets.
    glBindVertexArray(sprite_vao_);
    glBindBuffer(GL_ARRAY_BUFFER, sprite_vbo_);
    const std::size_t base = first * sizeof(Sprite);
    glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(Sprite), offset(base));
    glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Sprite), offset(base + offsetof(Sprite, color)));
    glUseProgram(program.id);
    glUniform2f(program.viewport, static_cast<float>(width_), static_cast<float>(height_));
    if (&program == &point_) {
        glDrawArraysInstanced(GL_POINTS, 0, 1, static_cast<GLsizei>(count));
    } else {
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(count));
    }
}

void GlRenderer::render(const Scene& scene) {
    if (scene.width <= 0 || scene.height <= 0) return;
    GLint target = 0;
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    resize_target(scene.width, scene.height);

    glBindFramebuffer(GL_FRAMEBUFFER, fbo_);
    glViewport(0, 0, scene.width, scene.height);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DITHER);
    glDisable(GL_PROGRAM_POINT_SIZE);
    glPointSize(1.0f);
    glClearColor(0.02f, 0.025f, 0.05f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    // With points, the ordinary bodies come first (snapped to their pixel here, in double
    // precision, like the software renderer) and the black holes after them.
    sprites_.clear();
    std::size_t points = 0;
    constexpr auto kHole = static_cast<std::uint8_t>(BodyKind::BlackHole);
    auto add = [&](std::size_t k, bool as_point) {
        if (!std::isfinite(scene.x[k]) || !std::isfinite(scene.y[k])) return;
        const double x = as_point ? std::floor(scene.x[k]) + 0.5 : scene.x[k];
        const double y = as_point ? std::floor(scene.y[k]) + 0.5 : scene.y[k];
        sprites_.push_back({static_cast<float>(x), static_cast<float>(y), static_cast<float>(scene.radius_px[k]),
                            scene.kind[k] == kHole ? 1.0f : 0.0f, scene.color[k]});
    };
    if (scene.points) {
        for (std::size_t k = 0; k < scene.size(); ++k) if (scene.kind[k] != kHole) add(k, true);
        points = sprites_.size();
        for (std::size_t k = 0; k < scene.size(); ++k) if (scene.kind[k] == kHole) add(k, false);
    } else {
        for (std::size_t k = 0; k < scene.size(); ++k) add(k, false);
    }
    glBindBuffer(GL_ARRAY_BUFFER, sprite_vbo_);
    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(sprites_.size() * sizeof(Sprite)), sprites_.data(),
                 GL_STREAM_DRAW);

    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE);
    if (scene.points) draw_sprites(point_, 0, points);
    else draw_sprites(glow_, 0, sprites_.size());

    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    segments_.clear();
    for (std::size_t k = 0; k < scene.seg_alpha.size(); ++k) {
        const double x0 = scene.seg_x0[k], y0 = scene.seg_y0[k], x1 = scene.seg_x1[k], y1 = scene.seg_y1[k];
        if (!(std::fabs(x0) < 1e9 && std::fabs(y0) < 1e9 && std::fabs(x1) < 1e9 && std::fabs(y1) < 1e9)) continue;
        segments_.push_back({static_cast<float>(x0), static_cast<float>(y0), static_cast<float>(x1),
                             static_cast<float>(y1), static_cast<float>(scene.seg_alpha[k]), scene.seg_color[k]});
    }
    if (!segments_.empty()) {
        glBindVertexArray(trail_vao_);
        glBindBuffer(GL_ARRAY_BUFFER, trail_vbo_);
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(segments_.size() * sizeof(Segment)), segments_.data(),
                     GL_STREAM_DRAW);
        glUseProgram(trail_.id);
        glUniform2f(trail_.viewport, static_cast<float>(width_), static_cast<float>(height_));
        glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, static_cast<GLsizei>(segments_.size()));
    }

    draw_sprites(disc_, points, sprites_.size() - points);

    glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(target));
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, texture_);
    glBindVertexArray(empty_vao_);
    glUseProgram(resolve_.id);
    glDrawArrays(GL_TRIANGLES, 0, 3);

    glBindVertexArray(0);
    glUseProgram(0);
}

}  // namespace eh::view::gl
