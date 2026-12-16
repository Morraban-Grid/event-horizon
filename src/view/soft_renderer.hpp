#pragma once

#include <vector>

#include "view/image.hpp"
#include "view/scene.hpp"

namespace eh::view {

/// Deterministic CPU renderer (spec 004 R15). Draws, in this order: the background, the
/// soft glow of the ordinary sprites (additive), the trail segments (anti-aliased lines,
/// alpha blended), then the sprites far to near: anti-aliased discs, and for a black hole
/// a black disc with a bright ring and a faint halo (additive). In a scene with `points`
/// set, ordinary sprites are one additive pixel each instead of a glow and a disc.
///
/// The result depends only on the scene: every pixel is computed by one thread with the
/// same operations in the same order, so the image is identical for any thread count.
/// Only IEEE additions, multiplications, divisions and square roots are used per pixel.
/// The float accumulation buffer is kept between calls, so rendering the same size again
/// does not allocate.
class SoftRenderer {
public:
    /// Renders into `image` (resized to the scene size). `threads` 0 = OpenMP default.
    void render(const Scene& scene, Image& image, int threads = 0);

private:
    std::vector<float> accum_;
};

}  // namespace eh::view
