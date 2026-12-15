#include "view/png.hpp"

#include <fstream>

#include "core/error.hpp"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBIW_ASSERT(x) ((void)0)
#include <stb_image_write.h>

namespace eh::view {

std::vector<std::uint8_t> encode_png(const Image& image) {
    if (image.width <= 0 || image.height <= 0 ||
        image.rgba.size() != static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4) {
        throw ValidationError("cannot encode an empty or inconsistent image");
    }
    int length = 0;
    unsigned char* bytes =
        stbi_write_png_to_mem(image.rgba.data(), image.width * 4, image.width, image.height, 4, &length);
    if (!bytes) throw Error("PNG encoding failed");
    std::vector<std::uint8_t> out(bytes, bytes + length);
    STBIW_FREE(bytes);
    return out;
}

void write_png(const std::filesystem::path& path, const Image& image) {
    const std::vector<std::uint8_t> bytes = encode_png(image);
    std::ofstream out(path, std::ios::binary);
    if (!out) throw IoError("cannot open for writing: " + path.string());
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out) throw IoError("write failed: " + path.string());
}

}  // namespace eh::view
