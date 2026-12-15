#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

#include "view/image.hpp"

namespace eh::view {

/// PNG bytes of an RGBA8 image (spec 004 R17, vendored `stb_image_write`). Throws
/// ValidationError for an empty image.
std::vector<std::uint8_t> encode_png(const Image& image);

/// Writes the PNG to a file. Throws IoError if it cannot be written.
void write_png(const std::filesystem::path& path, const Image& image);

}  // namespace eh::view
