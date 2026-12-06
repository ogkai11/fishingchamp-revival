#include "engine/render/image.h"

#include <fstream>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#pragma warning(push, 0)
#include <stb_image_write.h>
#pragma warning(pop)

namespace fc::render {
namespace {

void append_bytes(void* context, void* data, int size) {
  auto* out = static_cast<std::vector<unsigned char>*>(context);
  auto* bytes = static_cast<unsigned char*>(data);
  out->insert(out->end(), bytes, bytes + size);
}

}  // namespace

bool write_png_rgb(const std::filesystem::path& file, const Image& image, std::string& error) {
  if (image.width <= 0 || image.height <= 0 ||
      image.rgba.size() != static_cast<size_t>(image.width) * image.height * 4) {
    error = "write_png_rgb: empty or inconsistent image";
    return false;
  }
  std::vector<unsigned char> rgb(static_cast<size_t>(image.width) * image.height * 3);
  for (size_t i = 0, n = static_cast<size_t>(image.width) * image.height; i < n; ++i) {
    rgb[i * 3 + 0] = image.rgba[i * 4 + 0];
    rgb[i * 3 + 1] = image.rgba[i * 4 + 1];
    rgb[i * 3 + 2] = image.rgba[i * 4 + 2];
  }
  std::vector<unsigned char> png;
  png.reserve(rgb.size() / 8);
  if (!stbi_write_png_to_func(append_bytes, &png, image.width, image.height, 3, rgb.data(),
                              image.width * 3)) {
    error = "stbi_write_png_to_func failed";
    return false;
  }
  std::error_code ec;
  if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
  std::ofstream out(file, std::ios::binary | std::ios::trunc);
  if (!out) {
    error = "cannot open for writing: " + file.string();
    return false;
  }
  out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
  if (!out) {
    error = "write failed: " + file.string();
    return false;
  }
  return true;
}

}  // namespace fc::render
