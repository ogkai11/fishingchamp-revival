// CPU-side RGBA8 image (screenshots, test fixtures) and PNG output.
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fc::render {

struct Image {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;  // width * height * 4, rows top to bottom

  std::uint8_t* pixel(int x, int y) { return &rgba[(static_cast<size_t>(y) * width + x) * 4]; }
  const std::uint8_t* pixel(int x, int y) const {
    return &rgba[(static_cast<size_t>(y) * width + x) * 4];
  }
};

// Writes an RGB PNG (alpha dropped: the original back buffer is X8R8G8B8, alpha is meaningless).
// Creates parent folders. Returns false and fills `error` on failure.
bool write_png_rgb(const std::filesystem::path& file, const Image& image, std::string& error);

}  // namespace fc::render
