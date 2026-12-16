#pragma once

#include <vector>

#include "view/scene.hpp"

namespace eh::view::gl {

/// Draws the sprites of a Scene with OpenGL 3.3 (spec 004 R14), with the same formulas as
/// SoftRenderer: an additive glow pass, then anti-aliased discs far to near. Each pass is
/// one instanced draw call over the same instance buffer.
///
/// Needs a current 3.3 core context with glad loaded, from construction to destruction.
/// Trails and the black-hole ring and halo arrive in milestone 4.
class GlRenderer {
public:
    GlRenderer();  ///< Throws eh::Error if the shaders do not compile or link.
    ~GlRenderer();
    GlRenderer(const GlRenderer&) = delete;
    GlRenderer& operator=(const GlRenderer&) = delete;

    /// Clears the bound framebuffer and draws the scene into it. The viewport is set to
    /// the scene size.
    void render(const Scene& scene);

private:
    struct Instance {
        float x, y, radius, hole;
        std::uint32_t color;
    };
    std::vector<Instance> instances_;  // reused between frames
    unsigned glow_program_ = 0, disc_program_ = 0, vao_ = 0, vbo_ = 0;
    int glow_viewport_ = -1, disc_viewport_ = -1;
};

}  // namespace eh::view::gl
