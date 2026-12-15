#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace eh::view {

/// An RGBA8 image, row-major from the top, 4 bytes per pixel, straight (non-premultiplied)
/// alpha. The software renderer always writes alpha 255.
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;

    void resize(int w, int h) {
        width = w;
        height = h;
        rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    }
    std::uint8_t* pixel(int x, int y) {
        return rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
    }
    const std::uint8_t* pixel(int x, int y) const {
        return rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4;
    }
};

}  // namespace eh::view
