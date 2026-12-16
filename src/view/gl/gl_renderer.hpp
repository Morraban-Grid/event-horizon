#pragma once

#include <cstdint>
#include <vector>

#include "view/scene.hpp"

namespace eh::view::gl {

/// Draws a Scene with OpenGL 3.3 (spec 004 R14), with the same formulas and in the same
/// order as SoftRenderer: glow (or points, with level of detail), trail segments, then the
/// sprites far to near, black holes included. Everything is blended in a half-float
/// framebuffer and converted to 8 bits once at the end, as the software renderer does;
/// blending in 8 bits would clamp and round at every overlapping trail.
///
/// Needs a current 3.3 core context with glad loaded, from construction to destruction.
class GlRenderer {
public:
    GlRenderer();  ///< Throws eh::Error if the shaders do not compile or link.
    ~GlRenderer();
    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    /// Draws the scene, background included, into the framebuffer that is bound when it is
    /// called. The viewport is set to the scene size.
    void render(const Scene& scene);

private:
    struct Sprite {
        float x, y, radius, hole;
        std::uint32_t color;
    };
    struct Segment {
        float x0, y0, x1, y1, alpha;
        std::uint32_t color;
    };
    struct Program {
        unsigned id = 0;
        int viewport = -1;
    };

    void resize_target(int width, int height);
    void destroy() noexcept;
    void draw_sprites(const Program& program, std::size_t first, std::size_t count);

    std::vector<Sprite> sprites_;    // reused between frames
    std::vector<Segment> segments_;  // reused between frames
    Program glow_, point_, disc_, trail_, resolve_;
    unsigned sprite_vao_ = 0, sprite_vbo_ = 0, trail_vao_ = 0, trail_vbo_ = 0, empty_vao_ = 0;
    unsigned fbo_ = 0, texture_ = 0;
    int width_ = 0, height_ = 0;
};

}  // namespace eh::view::gl
